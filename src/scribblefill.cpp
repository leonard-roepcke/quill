#include "shaperecognition.h"
#include "strokegeometry.h"

#include <QPainterPath>
#include <QPoint>
#include <QPolygonF>
#include <QRectF>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace {

constexpr double gap_pt = 0.75;
constexpr double min_reach_pt = 0.35;
constexpr double min_radius_pixels = 0.75;
constexpr double pixels_per_pt = 2.0;
constexpr double max_mask_pixels = 4.5e5;
constexpr double fine_pixels_per_pt = 4.0;
constexpr double max_fine_pixels = 6.0e5;
constexpr double min_refine_gain = 1.5;
constexpr double sharp_pixels_per_pt = 2.5;
constexpr double fine_pad_pixels = 2.0;
constexpr double min_fine_area_fraction = 0.5;
constexpr double miter_limit = 8.0;
constexpr double short_edge_pixels = 3.0;
constexpr double sharpen_reach_pixels = 8.0;
constexpr double margin_pt = 6.0;
constexpr double min_window_pt = 40.0;
constexpr double stamp_spacing = 0.75;
constexpr double full_jump_fraction = 0.35;
constexpr double max_region_fraction = 0.9;
constexpr double simplify_pixels = 0.7;
constexpr double min_fill_area = 1.0;
constexpr double shape_match_area = 0.15;
constexpr double shape_match_slack_pt = 2.5;

using Path = std::vector<QPointF>;

struct Mask {
    int width = 0;
    int height = 0;
    double scale = 1;
    QPointF origin;
    std::vector<std::uint8_t> ink;
};

struct Span {
    int row = 0;
    int left = 0;
    int right = 0;
};

struct Obstacle {
    const Stroke* stroke = nullptr;
    QRectF bounds;
    double half_width = 0;
};

struct Component {
    std::vector<Span> spans;
    std::int64_t area = 0;
    bool leaked = false;
};

Path to_path(const std::vector<InkPoint>& points)
{
    Path path;
    path.reserve(points.size());
    for (const InkPoint& point : points)
        path.emplace_back(point.x, point.y);
    return path;
}

std::vector<InkPoint> to_ink(const Path& path, float pressure)
{
    std::vector<InkPoint> points;
    points.reserve(path.size());
    for (const QPointF& point : path)
        points.push_back({ float(point.x()), float(point.y()), pressure });
    return points;
}

double signed_area(const Path& polygon)
{
    double twice = 0;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const QPointF current = polygon[i];
        const QPointF next = polygon[(i + 1) % polygon.size()];
        twice += current.x() * next.y() - next.x() * current.y();
    }
    return twice / 2;
}

double polygon_area(const Path& polygon)
{
    return std::abs(signed_area(polygon));
}

double cross(QPointF origin, QPointF first, QPointF second)
{
    return (first.x() - origin.x()) * (second.y() - origin.y()) - (first.y() - origin.y()) * (second.x() - origin.x());
}

Path half_hull(const Path& sorted)
{
    Path hull;
    for (const QPointF& point : sorted) {
        while (hull.size() >= 2 && cross(hull[hull.size() - 2], hull.back(), point) <= 0)
            hull.pop_back();
        hull.push_back(point);
    }
    hull.pop_back();
    return hull;
}

Path convex_hull(Path points)
{
    std::sort(points.begin(), points.end(),
        [](QPointF first, QPointF second) { return std::pair(first.x(), first.y()) < std::pair(second.x(), second.y()); });
    if (points.size() < 3)
        return points;
    Path hull = half_hull(points);
    const Path upper = half_hull(Path(points.rbegin(), points.rend()));
    hull.insert(hull.end(), upper.begin(), upper.end());
    return hull;
}

std::optional<std::vector<InkPoint>> hull_region(const std::vector<InkPoint>& scribble)
{
    const Path hull = convex_hull(to_path(scribble));
    if (hull.size() < 3 || polygon_area(hull) < min_fill_area)
        return std::nullopt;
    return to_ink(hull, 1);
}

bool same_path(const std::vector<InkPoint>& first, const std::vector<InkPoint>& second)
{
    return first.size() == second.size() && std::ranges::equal(first, second,
        [](const InkPoint& left, const InkPoint& right) { return left.x == right.x && left.y == right.y; });
}

double ink_radius(const Stroke& stroke, const InkPoint& point)
{
    if (stroke.kind == StrokeKind::Fill)
        return 0;
    return stroke_radius(stroke.width, point.pressure, stroke.kind == StrokeKind::Pen);
}

double mean_radius(const Stroke& stroke)
{
    double sum = 0;
    for (const InkPoint& point : stroke.points)
        sum += ink_radius(stroke, point);
    return sum / double(stroke.points.size());
}

double max_radius(const Stroke& stroke)
{
    double widest = 0;
    for (const InkPoint& point : stroke.points)
        widest = std::max(widest, ink_radius(stroke, point));
    return widest;
}

QRectF points_bounds(const std::vector<InkPoint>& points)
{
    float left = std::numeric_limits<float>::max();
    float top = left;
    float right = std::numeric_limits<float>::lowest();
    float bottom = right;
    for (const InkPoint& point : points) {
        left = std::min(left, point.x);
        top = std::min(top, point.y);
        right = std::max(right, point.x);
        bottom = std::max(bottom, point.y);
    }
    return QRectF(QPointF(left, top), QPointF(right, bottom));
}

std::vector<Obstacle> obstacles_of(const std::vector<Stroke>& strokes, const std::vector<InkPoint>& scribble)
{
    std::vector<Obstacle> obstacles;
    for (const Stroke& stroke : strokes) {
        if (stroke.points.empty() || same_path(stroke.points, scribble))
            continue;
        const double radius = max_radius(stroke) + gap_pt;
        const double half_width = stroke.kind == StrokeKind::Fill ? 0.0 : mean_radius(stroke);
        obstacles.push_back({ &stroke, points_bounds(stroke.points).adjusted(-radius, -radius, radius, radius), half_width });
    }
    return obstacles;
}

QRectF full_area(const std::vector<Obstacle>& obstacles, const std::vector<InkPoint>& scribble)
{
    QRectF area = points_bounds(scribble);
    for (const Obstacle& obstacle : obstacles)
        area = area.united(obstacle.bounds);
    return area.adjusted(-margin_pt, -margin_pt, margin_pt, margin_pt);
}

QRectF grown_window(const QRectF& window, const QRectF& full)
{
    const double grow = std::max({ window.width(), window.height(), min_window_pt });
    const QRectF grown = window.adjusted(-grow, -grow, grow, grow).intersected(full);
    const bool most_of_page = grown.width() * grown.height() > full_jump_fraction * full.width() * full.height();
    return most_of_page ? full : grown;
}

struct Interval {
    double low = std::numeric_limits<double>::max();
    double high = std::numeric_limits<double>::lowest();
};

Interval with_disk(Interval interval, QPointF center, double radius, double height)
{
    const double offset = height - center.y();
    if (std::abs(offset) > radius)
        return interval;
    const double half = std::sqrt(radius * radius - offset * offset);
    return { std::min(interval.low, center.x() - half), std::max(interval.high, center.x() + half) };
}

Interval with_band(Interval interval, const std::array<QPointF, 4>& corners, double height)
{
    for (std::size_t i = 0; i < 4; ++i) {
        const QPointF first = corners[i];
        const QPointF second = corners[(i + 1) % 4];
        if (first.y() == second.y() || height < std::min(first.y(), second.y()) || height > std::max(first.y(), second.y()))
            continue;
        const double x = first.x() + (height - first.y()) / (second.y() - first.y()) * (second.x() - first.x());
        interval = { std::min(interval.low, x), std::max(interval.high, x) };
    }
    return interval;
}

std::array<QPointF, 4> band_corners(QPointF start, QPointF end, double radius)
{
    const QPointF direction = end - start;
    const double length = std::hypot(direction.x(), direction.y());
    if (length < 1e-9)
        return { start, start, start, start };
    const QPointF normal = QPointF(-direction.y(), direction.x()) * (radius / length);
    return { start + normal, end + normal, end - normal, start - normal };
}

void stamp_capsule_inplace(Mask& mask, QPointF start, QPointF end, double radius)
{
    const int top = std::max(0, int(std::floor(std::min(start.y(), end.y()) - radius)));
    const int bottom = std::min(mask.height - 1, int(std::ceil(std::max(start.y(), end.y()) + radius)));
    const std::array<QPointF, 4> corners = band_corners(start, end, radius);
    for (int row = top; row <= bottom; ++row) {
        const double height = row + 0.5;
        const Interval interval = with_band(with_disk(with_disk({}, start, radius, height), end, radius, height), corners, height);
        const int left = std::max(0, int(std::ceil(interval.low - 0.5)));
        const int right = std::min(mask.width - 1, int(std::floor(interval.high - 0.5)));
        if (left <= right)
            std::fill_n(mask.ink.begin() + std::ptrdiff_t(row) * mask.width + left, right - left + 1, 1);
    }
}

void stamp_disk_inplace(Mask& mask, QPointF center, double radius)
{
    const int top = std::max(0, int(std::ceil(center.y() - radius - 0.5)));
    const int bottom = std::min(mask.height - 1, int(std::floor(center.y() + radius - 0.5)));
    for (int row = top; row <= bottom; ++row) {
        const double offset = row + 0.5 - center.y();
        const double half = std::sqrt(std::max(radius * radius - offset * offset, 0.0));
        const int left = std::max(0, int(std::ceil(center.x() - half - 0.5)));
        const int right = std::min(mask.width - 1, int(std::floor(center.x() + half - 0.5)));
        if (left <= right)
            std::fill_n(mask.ink.begin() + std::ptrdiff_t(row) * mask.width + left, right - left + 1, 1);
    }
}

void stamp_segment_inplace(Mask& mask, QPointF start, QPointF end, double radius)
{
    const QPointF direction = end - start;
    if (QPointF::dotProduct(direction, direction) <= radius * radius)
        stamp_disk_inplace(mask, end, radius);
    else
        stamp_capsule_inplace(mask, start, end, radius);
}

void stamp_stroke_inplace(Mask& mask, const Stroke& stroke)
{
    const auto pixel = [&mask](const InkPoint& point) { return (QPointF(point.x, point.y) - mask.origin) * mask.scale; };
    const auto radius_of = [&mask, &stroke](const InkPoint& point) {
        return std::max((ink_radius(stroke, point) + gap_pt) * mask.scale, min_radius_pixels);
    };
    const std::vector<InkPoint>& points = stroke.points;
    QPointF stamped = pixel(points.front());
    double stamped_radius = radius_of(points.front());
    stamp_disk_inplace(mask, stamped, stamped_radius);
    for (std::size_t i = 1; i < points.size(); ++i) {
        const QPointF next = pixel(points[i]);
        const double radius = std::max(stamped_radius, radius_of(points[i]));
        const QPointF step = next - stamped;
        if (QPointF::dotProduct(step, step) < stamp_spacing * stamp_spacing * radius * radius && i + 1 < points.size())
            continue;
        stamp_segment_inplace(mask, stamped, next, radius);
        stamped = next;
        stamped_radius = radius_of(points[i]);
    }
    if (stroke.kind == StrokeKind::Fill)
        stamp_segment_inplace(mask, stamped, pixel(points.front()), stamped_radius);
}

Mask rasterized(const std::vector<Obstacle>& obstacles, const QRectF& area, double scale)
{
    Mask mask;
    mask.scale = scale;
    mask.origin = area.topLeft();
    mask.width = std::max(3, int(std::ceil(area.width() * mask.scale)));
    mask.height = std::max(3, int(std::ceil(area.height() * mask.scale)));
    mask.ink.assign(std::size_t(mask.width) * std::size_t(mask.height), 0);
    for (const Obstacle& obstacle : obstacles)
        if (obstacle.bounds.intersects(area))
            stamp_stroke_inplace(mask, *obstacle.stroke);
    return mask;
}

std::optional<QPoint> pixel_of(const Mask& mask, QPointF point)
{
    const QPointF local = (point - mask.origin) * mask.scale;
    const int column = int(std::floor(local.x()));
    const int row = int(std::floor(local.y()));
    if (column < 0 || row < 0 || column >= mask.width || row >= mask.height)
        return std::nullopt;
    return QPoint(column, row);
}

struct Flood {
    Component component;
    std::vector<std::int32_t> labels;
};

bool open_cell(const Mask& mask, const std::vector<std::int32_t>& labels, int column, int row)
{
    const auto index = std::size_t(row) * std::size_t(mask.width) + std::size_t(column);
    return mask.ink[index] == 0 && labels[index] == 0;
}

Span claimed_span(const Mask& mask, const std::vector<std::int32_t>& labels, QPoint seed)
{
    int left = seed.x();
    int right = seed.x();
    while (left > 0 && open_cell(mask, labels, left - 1, seed.y()))
        --left;
    while (right + 1 < mask.width && open_cell(mask, labels, right + 1, seed.y()))
        ++right;
    return { seed.y(), left, right };
}

std::vector<QPoint> neighbour_seeds(const Mask& mask, const std::vector<std::int32_t>& labels, const Span& span)
{
    std::vector<QPoint> seeds;
    for (const int row : { span.row - 1, span.row + 1 }) {
        bool previous_open = false;
        for (int column = span.left; column <= span.right; ++column) {
            const bool open = open_cell(mask, labels, column, row);
            if (open && !previous_open)
                seeds.emplace_back(column, row);
            previous_open = open;
        }
    }
    return seeds;
}

bool meets_other_flood(const Mask& mask, const std::vector<std::int32_t>& labels, const Span& span, std::int32_t label)
{
    const auto foreign = [&](int column, int row) {
        if (column < 0 || row < 0 || column >= mask.width || row >= mask.height)
            return false;
        const auto index = std::size_t(row) * std::size_t(mask.width) + std::size_t(column);
        return mask.ink[index] == 0 && labels[index] != 0 && labels[index] != label;
    };
    if (foreign(span.left - 1, span.row) || foreign(span.right + 1, span.row))
        return true;
    for (int column = span.left; column <= span.right; ++column)
        if (foreign(column, span.row - 1) || foreign(column, span.row + 1))
            return true;
    return false;
}

bool touches_border(const Mask& mask, const Span& span)
{
    return span.row == 0 || span.row == mask.height - 1 || span.left == 0 || span.right == mask.width - 1;
}

Flood flooded(const Mask& mask, std::vector<std::int32_t> labels, QPoint seed, std::int32_t label, bool after_leak)
{
    Flood flood { {}, std::move(labels) };
    std::vector<QPoint> stack { seed };
    while (!stack.empty()) {
        const QPoint next = stack.back();
        stack.pop_back();
        if (!open_cell(mask, flood.labels, next.x(), next.y()))
            continue;
        const Span span = claimed_span(mask, flood.labels, next);
        std::fill_n(flood.labels.begin() + std::ptrdiff_t(span.row) * mask.width + span.left, span.right - span.left + 1, label);
        flood.component.spans.push_back(span);
        flood.component.area += span.right - span.left + 1;
        if (touches_border(mask, span) || (after_leak && meets_other_flood(mask, flood.labels, span, label))) {
            flood.component.leaked = true;
            return flood;
        }
        const std::vector<QPoint> seeds = neighbour_seeds(mask, flood.labels, span);
        stack.insert(stack.end(), seeds.begin(), seeds.end());
    }
    return flood;
}

std::optional<Component> seeded_region(const Mask& mask, const std::vector<InkPoint>& scribble)
{
    std::vector<std::int32_t> labels(mask.ink.size(), 0);
    std::vector<Component> components;
    std::vector<int> votes;
    for (const InkPoint& point : scribble) {
        const std::optional<QPoint> pixel = pixel_of(mask, QPointF(point.x, point.y));
        if (!pixel)
            continue;
        const auto index = std::size_t(pixel->y()) * std::size_t(mask.width) + std::size_t(pixel->x());
        if (mask.ink[index] != 0)
            continue;
        if (labels[index] == 0) {
            const bool after_leak = std::ranges::any_of(components, &Component::leaked);
            Flood flood = flooded(mask, std::move(labels), *pixel, std::int32_t(components.size() + 1), after_leak);
            labels = std::move(flood.labels);
            components.push_back(std::move(flood.component));
            votes.push_back(0);
        }
        ++votes[std::size_t(labels[index] - 1)];
    }
    if (components.empty())
        return std::nullopt;
    const auto best = std::size_t(std::ranges::max_element(votes) - votes.begin());
    return std::move(components[best]);
}

struct Grid {
    int left = 0;
    int top = 0;
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> cells;
};

Grid padded_bounds(const Component& component, int pad)
{
    int left = std::numeric_limits<int>::max();
    int top = left;
    int right = std::numeric_limits<int>::min();
    int bottom = right;
    for (const Span& span : component.spans) {
        left = std::min(left, span.left);
        right = std::max(right, span.right);
        top = std::min(top, span.row);
        bottom = std::max(bottom, span.row);
    }
    return { left - pad, top - pad, right - left + 1 + 2 * pad, bottom - top + 1 + 2 * pad, {} };
}

Grid dilated(const Component& component, int radius)
{
    Grid grid = padded_bounds(component, radius + 1);
    grid.cells.assign(std::size_t(grid.width) * std::size_t(grid.height), 0);
    std::vector<int> reach;
    for (int offset = -radius; offset <= radius; ++offset)
        reach.push_back(int(std::floor(std::sqrt(double(radius * radius - offset * offset)))));
    for (const Span& span : component.spans)
        for (int offset = -radius; offset <= radius; ++offset) {
            const int half = reach[std::size_t(offset + radius)];
            const int row = span.row + offset - grid.top;
            const int start = span.left - half - grid.left;
            std::fill_n(grid.cells.begin() + std::ptrdiff_t(row) * grid.width + start, span.right - span.left + 1 + 2 * half, 1);
        }
    return grid;
}

bool inside(const Grid& grid, int column, int row)
{
    if (column < 0 || row < 0 || column >= grid.width || row >= grid.height)
        return false;
    return grid.cells[std::size_t(row * grid.width + column)] != 0;
}

bool inside_quadrant(const Grid& grid, QPoint corner, QPoint quadrant)
{
    return inside(grid, corner.x() + (quadrant.x() > 0 ? 0 : -1), corner.y() + (quadrant.y() > 0 ? 0 : -1));
}

QPoint next_heading(const Grid& grid, QPoint corner, QPoint heading)
{
    const QPoint right_turn(-heading.y(), heading.x());
    const QPoint left_turn(heading.y(), -heading.x());
    if (!inside_quadrant(grid, corner, heading + right_turn))
        return right_turn;
    if (inside_quadrant(grid, corner, heading + left_turn))
        return left_turn;
    return heading;
}

Path traced_contour(const Grid& grid)
{
    const auto first = std::size_t(std::ranges::find(grid.cells, 1) - grid.cells.begin());
    const QPoint start(int(first % std::size_t(grid.width)), int(first / std::size_t(grid.width)));
    QPoint corner = start;
    QPoint heading(1, 0);
    Path contour;
    const std::size_t limit = 4 * grid.cells.size() + 8;
    for (std::size_t step = 0; step < limit; ++step) {
        const QPoint next = corner + heading;
        contour.push_back(QPointF(corner + next) / 2.0);
        corner = next;
        heading = next_heading(grid, corner, heading);
        if (corner == start && heading == QPoint(1, 0))
            break;
    }
    return contour;
}

double point_line_distance(QPointF point, QPointF start, QPointF end)
{
    const QPointF direction = end - start;
    const double length = std::hypot(direction.x(), direction.y());
    if (length < 1e-9)
        return std::hypot(point.x() - start.x(), point.y() - start.y());
    const QPointF offset = point - start;
    return std::abs(direction.x() * offset.y() - direction.y() * offset.x()) / length;
}

std::vector<std::uint8_t> douglas_peucker_keep(const Path& path, double epsilon)
{
    std::vector<std::uint8_t> keep(path.size(), 0);
    keep.front() = 1;
    keep.back() = 1;
    std::vector<std::pair<std::size_t, std::size_t>> pending { { 0, path.size() - 1 } };
    while (!pending.empty()) {
        const auto [first, last] = pending.back();
        pending.pop_back();
        double worst = epsilon;
        std::size_t worst_index = first;
        for (std::size_t i = first + 1; i < last; ++i) {
            const double deviation = point_line_distance(path[i], path[first], path[last]);
            if (deviation > worst) {
                worst = deviation;
                worst_index = i;
            }
        }
        if (worst_index == first)
            continue;
        keep[worst_index] = 1;
        pending.emplace_back(first, worst_index);
        pending.emplace_back(worst_index, last);
    }
    return keep;
}

Path simplified_ring(const Path& ring, double epsilon)
{
    if (ring.size() < 4)
        return ring;
    Path closed = ring;
    closed.push_back(ring.front());
    const std::vector<std::uint8_t> keep = douglas_peucker_keep(closed, epsilon);
    Path simplified;
    for (std::size_t i = 0; i + 1 < closed.size(); ++i)
        if (keep[i] != 0)
            simplified.push_back(closed[i]);
    return simplified;
}

Path to_page(const Mask& mask, const Grid& grid, const Path& contour)
{
    Path page;
    page.reserve(contour.size());
    for (const QPointF& point : contour)
        page.push_back(mask.origin + (point + QPointF(grid.left, grid.top)) / mask.scale);
    return page;
}

double length_of(QPointF vector)
{
    return std::hypot(vector.x(), vector.y());
}

QPointF edge_of(const Path& ring, std::size_t index)
{
    return ring[(index + 1) % ring.size()] - ring[index];
}

double turn_at(const Path& ring, std::size_t index)
{
    const QPointF before = edge_of(ring, (index + ring.size() - 1) % ring.size());
    const QPointF after = edge_of(ring, index);
    return before.x() * after.y() - before.y() * after.x();
}

std::optional<QPointF> lines_meet(QPointF first_start, QPointF first_direction, QPointF second_start, QPointF second_direction)
{
    const double denominator = first_direction.x() * second_direction.y() - first_direction.y() * second_direction.x();
    if (std::abs(denominator) < 1e-9 * length_of(first_direction) * length_of(second_direction))
        return std::nullopt;
    const QPointF offset = second_start - first_start;
    const double along = (offset.x() * second_direction.y() - offset.y() * second_direction.x()) / denominator;
    return first_start + first_direction * along;
}

std::optional<QPointF> sharp_corner(const Path& ring, std::size_t index, double short_length, double reach)
{
    const std::size_t count = ring.size();
    const QPointF before = edge_of(ring, (index + count - 1) % count);
    const QPointF edge = edge_of(ring, index);
    const QPointF after = edge_of(ring, (index + 1) % count);
    if (length_of(edge) >= short_length || length_of(before) < 2 * short_length || length_of(after) < 2 * short_length)
        return std::nullopt;
    const double orientation = signed_area(ring);
    if (turn_at(ring, index) * orientation <= 0 || turn_at(ring, (index + 1) % count) * orientation <= 0)
        return std::nullopt;
    const std::optional<QPointF> corner = lines_meet(ring[index], before, ring[(index + 1) % count], after);
    const QPointF middle = (ring[index] + ring[(index + 1) % count]) / 2;
    if (!corner || length_of(*corner - middle) > reach)
        return std::nullopt;
    return corner;
}

Path sharpened(const Path& ring, double short_length, double reach)
{
    if (ring.size() < 5)
        return ring;
    std::vector<std::optional<QPointF>> corners;
    corners.reserve(ring.size());
    for (std::size_t i = 0; i < ring.size(); ++i)
        corners.push_back(sharp_corner(ring, i, short_length, reach));
    Path result;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        if (corners[i])
            result.push_back(*corners[i]);
        else if (!corners[(i + ring.size() - 1) % ring.size()])
            result.push_back(ring[i]);
    }
    return result;
}

QPointF outward_normal(QPointF edge, double orientation)
{
    const double length = length_of(edge);
    const QPointF normal(edge.y() / length, -edge.x() / length);
    return orientation > 0 ? normal : -normal;
}

Path mitered(const Path& ring, double distance)
{
    const double orientation = signed_area(ring);
    Path result;
    result.reserve(ring.size() + ring.size() / 4);
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const QPointF before = outward_normal(edge_of(ring, (i + ring.size() - 1) % ring.size()), orientation);
        const QPointF after = outward_normal(edge_of(ring, i), orientation);
        const double alignment = 1 + QPointF::dotProduct(before, after);
        const QPointF miter = (before + after) * (distance / std::max(alignment, 1e-9));
        if (alignment > 1e-6 && length_of(miter) <= miter_limit * distance) {
            result.push_back(ring[i] + miter);
            continue;
        }
        result.push_back(ring[i] + before * distance);
        result.push_back(ring[i] + after * distance);
    }
    return result;
}

Path without_repeats(const Path& ring, double tolerance)
{
    Path result;
    for (const QPointF& point : ring)
        if (result.empty() || length_of(point - result.back()) > tolerance)
            result.push_back(point);
    while (result.size() > 1 && length_of(result.front() - result.back()) <= tolerance)
        result.pop_back();
    return result;
}

Path untangled(const Path& ring)
{
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    path.addPolygon(QPolygonF(QList<QPointF>(ring.begin(), ring.end())));
    path.closeSubpath();
    Path largest;
    double largest_area = 0;
    for (const QPolygonF& polygon : path.simplified().toFillPolygons()) {
        const Path candidate(polygon.begin(), polygon.end());
        const double area = polygon_area(candidate);
        if (area > largest_area) {
            largest_area = area;
            largest = candidate;
        }
    }
    return without_repeats(largest, 1e-6);
}

std::optional<Path> outline_of(const Mask& mask, const Component& region, double reach_under_ink)
{
    const Grid grid = dilated(region, 0);
    const Path traced = to_page(mask, grid, simplified_ring(traced_contour(grid), simplify_pixels));
    const Path ring = without_repeats(sharpened(traced, short_edge_pixels / mask.scale, sharpen_reach_pixels / mask.scale), 1e-6);
    if (ring.size() < 3 || polygon_area(ring) < min_fill_area)
        return std::nullopt;
    const Path outline = untangled(mitered(ring, gap_pt + reach_under_ink));
    if (outline.size() < 3 || polygon_area(outline) < min_fill_area)
        return std::nullopt;
    return outline;
}

QRectF region_bounds(const Mask& mask, const Component& region)
{
    const Grid grid = padded_bounds(region, 0);
    const QPointF top_left = mask.origin + QPointF(grid.left, grid.top) / mask.scale;
    return QRectF(top_left, QSizeF(grid.width, grid.height) / mask.scale);
}

double reach_under_ink(const std::vector<Obstacle>& obstacles, const QRectF& bounds)
{
    const QRectF near = bounds.adjusted(-gap_pt, -gap_pt, gap_pt, gap_pt);
    double thinnest = std::numeric_limits<double>::max();
    for (const Obstacle& obstacle : obstacles)
        if (obstacle.half_width > 0 && obstacle.bounds.intersects(near))
            thinnest = std::min(thinnest, obstacle.half_width);
    return thinnest == std::numeric_limits<double>::max() ? min_reach_pt : std::max(thinnest, min_reach_pt);
}

double mask_scale(const QRectF& area, double pixels, double limit)
{
    return std::min(limit, std::sqrt(pixels / std::max(area.width() * area.height(), 1.0)));
}

struct Located {
    Mask mask;
    Component region;
};

Located refined(const std::vector<Obstacle>& obstacles, Located coarse, const std::vector<InkPoint>& scribble)
{
    const double pad = fine_pad_pixels / coarse.mask.scale + gap_pt;
    const QRectF window = region_bounds(coarse.mask, coarse.region).adjusted(-pad, -pad, pad, pad);
    const double scale = mask_scale(window, max_fine_pixels, fine_pixels_per_pt);
    if (scale <= coarse.mask.scale || (scale < coarse.mask.scale * min_refine_gain && scale < sharp_pixels_per_pt))
        return coarse;
    Mask mask = rasterized(obstacles, window, scale);
    const std::optional<Component> region = seeded_region(mask, scribble);
    if (!region || region->leaked)
        return coarse;
    const double coarse_area = double(coarse.region.area) / (coarse.mask.scale * coarse.mask.scale);
    if (double(region->area) / (scale * scale) < min_fine_area_fraction * coarse_area)
        return coarse;
    return { std::move(mask), *region };
}

std::optional<Located> located_region(const std::vector<Obstacle>& obstacles, const std::vector<InkPoint>& scribble)
{
    const QRectF full = full_area(obstacles, scribble);
    const double full_pixels = full.width() * full.height();
    QRectF window = grown_window(points_bounds(scribble), full);
    while (true) {
        Mask mask = rasterized(obstacles, window, mask_scale(window, max_mask_pixels, pixels_per_pt));
        std::optional<Component> region = seeded_region(mask, scribble);
        if (!region)
            return std::nullopt;
        const double region_pt = double(region->area) / (mask.scale * mask.scale);
        if (!region->leaked) {
            if (region_pt > max_region_fraction * full_pixels)
                return std::nullopt;
            return Located { std::move(mask), std::move(*region) };
        }
        if (window == full)
            return std::nullopt;
        window = grown_window(window, full);
    }
}

std::optional<Path> enclosed_region(const std::vector<Stroke>& page_strokes, const std::vector<InkPoint>& scribble)
{
    const std::vector<Obstacle> obstacles = obstacles_of(page_strokes, scribble);
    if (obstacles.empty())
        return std::nullopt;
    std::optional<Located> coarse = located_region(obstacles, scribble);
    if (!coarse)
        return std::nullopt;
    const Located fine = refined(obstacles, std::move(*coarse), scribble);
    return outline_of(fine.mask, fine.region, reach_under_ink(obstacles, region_bounds(fine.mask, fine.region)));
}

bool closed_kind(ShapeKind kind)
{
    return kind != ShapeKind::Line;
}

QRectF path_bounds(const Path& path)
{
    return QPolygonF(QList<QPointF>(path.begin(), path.end())).boundingRect();
}

bool matches_shape(const Path& region, const Stroke& stroke)
{
    if (!stroke.shape || !closed_kind(stroke.shape->kind))
        return false;
    const Path outline = to_path(shape_points(*stroke.shape, 1));
    if (outline.size() < 3)
        return false;
    const double slack = stroke.width / 2.0 + shape_match_slack_pt;
    const QRectF region_bounds = path_bounds(region);
    const QRectF shape_bounds = path_bounds(outline);
    const bool bounds_match = std::abs(region_bounds.left() - shape_bounds.left()) <= slack
        && std::abs(region_bounds.right() - shape_bounds.right()) <= slack
        && std::abs(region_bounds.top() - shape_bounds.top()) <= slack
        && std::abs(region_bounds.bottom() - shape_bounds.bottom()) <= slack;
    const double shape_area = polygon_area(outline);
    return bounds_match && shape_area > 0 && std::abs(polygon_area(region) - shape_area) <= shape_match_area * shape_area;
}

std::optional<ShapeGeometry> matching_shape(const std::vector<Stroke>& page_strokes, const Path& region)
{
    for (const Stroke& stroke : page_strokes)
        if (matches_shape(region, stroke))
            return stroke.shape;
    return std::nullopt;
}

}

std::optional<std::vector<InkPoint>> scribble_fill_region(const std::vector<Stroke>& page_strokes,
    const std::vector<InkPoint>& scribble)
{
    if (scribble.size() < 3)
        return std::nullopt;
    const std::optional<Path> region = enclosed_region(page_strokes, scribble);
    if (!region)
        return hull_region(scribble);
    if (const std::optional<ShapeGeometry> shape = matching_shape(page_strokes, *region))
        return shape_points(*shape, 1);
    return to_ink(*region, 1);
}

std::optional<ShapeGeometry> region_shape(const std::vector<Stroke>& page_strokes, const std::vector<InkPoint>& region)
{
    for (const Stroke& stroke : page_strokes) {
        if (!stroke.shape || !closed_kind(stroke.shape->kind))
            continue;
        if (same_path(shape_points(*stroke.shape, 1), region))
            return stroke.shape;
    }
    return std::nullopt;
}
