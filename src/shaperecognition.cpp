#include "shaperecognition.h"

#include <QLineF>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>

namespace {

constexpr double pi = std::numbers::pi;
constexpr double min_shape_size = 8.0;
constexpr int loop_samples = 96;
constexpr double recognize_gap_fraction = 0.12;
constexpr double fill_gap_fraction = 0.2;
constexpr double line_deviation_fraction = 0.06;
constexpr double line_length_ratio = 1.12;
constexpr double line_simplify_fraction = 0.02;
constexpr double polygon_epsilon_fraction = 0.045;
constexpr double polygon_mean_error_fraction = 0.035;
constexpr double polygon_max_error_fraction = 0.1;
constexpr double collinear_turn = 35.0 * pi / 180.0;
constexpr double rectangle_turn_tolerance = 25.0 * pi / 180.0;
constexpr double min_triangle_turn = 50.0 * pi / 180.0;
constexpr double max_triangle_turn = 160.0 * pi / 180.0;
constexpr double ellipse_mean_error = 0.07;
constexpr double ellipse_max_error = 0.22;
constexpr double axis_snap_angle = 10.0 * pi / 180.0;
constexpr double square_snap_ratio = 0.1;
constexpr double circle_snap_ratio = 0.9;
constexpr int ellipse_points = 64;
constexpr int edge_segments = 8;
constexpr int line_points = 32;
constexpr double scribble_turn = 120.0 * pi / 180.0;
constexpr int scribble_min_turns = 4;
constexpr double scribble_length_ratio = 4.0;
constexpr double scribble_epsilon_fraction = 0.03;
constexpr double fill_inside_fraction = 0.8;
constexpr double min_fill_area = 1.0;

using Path = std::vector<QPointF>;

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

double distance(QPointF first, QPointF second)
{
    return std::hypot(first.x() - second.x(), first.y() - second.y());
}

double path_length(const Path& path)
{
    double length = 0;
    for (std::size_t i = 1; i < path.size(); ++i)
        length += distance(path[i - 1], path[i]);
    return length;
}

QRectF bounds_of(const Path& path)
{
    return QPolygonF(QList<QPointF>(path.begin(), path.end())).boundingRect();
}

double diagonal_of(const Path& path)
{
    const QRectF bounds = bounds_of(path);
    return std::hypot(bounds.width(), bounds.height());
}

float average_pressure(const std::vector<InkPoint>& points)
{
    const double sum = std::accumulate(points.begin(), points.end(), 0.0,
        [](double total, const InkPoint& point) { return total + point.pressure; });
    return std::clamp(float(sum / double(points.size())), 0.05f, 1.0f);
}

double point_line_distance(QPointF point, QPointF start, QPointF end)
{
    const QPointF direction = end - start;
    const double length = std::hypot(direction.x(), direction.y());
    if (length < 1e-9)
        return distance(point, start);
    const QPointF offset = point - start;
    return std::abs(direction.x() * offset.y() - direction.y() * offset.x()) / length;
}

double point_segment_distance(QPointF point, QPointF start, QPointF end)
{
    const QPointF direction = end - start;
    const double length_squared = QPointF::dotProduct(direction, direction);
    if (length_squared < 1e-12)
        return distance(point, start);
    const double along = std::clamp(QPointF::dotProduct(point - start, direction) / length_squared, 0.0, 1.0);
    return distance(point, start + direction * along);
}

Path resample(const Path& path, int count)
{
    const double length = path_length(path);
    if (path.size() < 2 || length <= 0 || count < 2)
        return path;
    const double spacing = length / (count - 1);
    Path samples { path.front() };
    double travelled = 0;
    double next = spacing;
    for (std::size_t i = 1; i < path.size(); ++i) {
        const double segment = distance(path[i - 1], path[i]);
        for (; segment > 0 && travelled + segment >= next && int(samples.size()) < count; next += spacing)
            samples.push_back(path[i - 1] + (path[i] - path[i - 1]) * ((next - travelled) / segment));
        travelled += segment;
    }
    if (int(samples.size()) < count)
        samples.push_back(path.back());
    return samples;
}

std::vector<std::size_t> douglas_peucker(const Path& path, std::size_t first, std::size_t last, double epsilon)
{
    double worst = -1;
    std::size_t worst_index = first;
    for (std::size_t i = first + 1; i < last; ++i) {
        const double deviation = point_line_distance(path[i], path[first], path[last]);
        if (deviation > worst) {
            worst = deviation;
            worst_index = i;
        }
    }
    if (worst <= epsilon)
        return { first };
    std::vector<std::size_t> head = douglas_peucker(path, first, worst_index, epsilon);
    const std::vector<std::size_t> tail = douglas_peucker(path, worst_index, last, epsilon);
    head.insert(head.end(), tail.begin(), tail.end());
    return head;
}

Path simplify_open(const Path& path, double epsilon)
{
    if (path.size() < 3)
        return path;
    Path simplified;
    for (const std::size_t index : douglas_peucker(path, 0, path.size() - 1, epsilon))
        simplified.push_back(path[index]);
    simplified.push_back(path.back());
    return simplified;
}

double turn_angle(QPointF before, QPointF at, QPointF after)
{
    const QPointF incoming = at - before;
    const QPointF outgoing = after - at;
    const double cross = incoming.x() * outgoing.y() - incoming.y() * outgoing.x();
    return std::atan2(cross, QPointF::dotProduct(incoming, outgoing));
}

int sharp_turns(const Path& path, double threshold)
{
    int count = 0;
    for (std::size_t i = 1; i + 1 < path.size(); ++i)
        if (std::abs(turn_angle(path[i - 1], path[i], path[i + 1])) > threshold)
            ++count;
    return count;
}

std::optional<Path> closed_loop(const Path& path, double gap_fraction)
{
    if (path.size() < 4)
        return std::nullopt;
    const double length = path_length(path);
    const std::size_t tail_start = path.size() * 3 / 4;
    std::size_t closest = path.size() - 1;
    for (std::size_t i = tail_start; i < path.size(); ++i)
        if (distance(path[i], path.front()) < distance(path[closest], path.front()))
            closest = i;
    if (length <= 0 || distance(path[closest], path.front()) > gap_fraction * length)
        return std::nullopt;
    return Path(path.begin(), path.begin() + std::ptrdiff_t(closest) + 1);
}

Path closed_samples(const Path& loop)
{
    Path closed = loop;
    closed.push_back(loop.front());
    Path samples = resample(closed, loop_samples + 1);
    samples.pop_back();
    return samples;
}

QPointF ring_at(const Path& ring, std::ptrdiff_t index)
{
    const auto size = std::ptrdiff_t(ring.size());
    return ring[std::size_t(((index % size) + size) % size)];
}

double total_turning(const Path& ring)
{
    double total = 0;
    for (std::ptrdiff_t i = 0; i < std::ptrdiff_t(ring.size()); ++i)
        total += turn_angle(ring_at(ring, i - 1), ring_at(ring, i), ring_at(ring, i + 1));
    return total;
}

QPointF centroid_of(const Path& path)
{
    const QPointF sum = std::accumulate(path.begin(), path.end(), QPointF());
    return sum / double(path.size());
}

std::size_t farthest_from(const Path& path, QPointF origin)
{
    std::size_t best = 0;
    for (std::size_t i = 1; i < path.size(); ++i)
        if (distance(path[i], origin) > distance(path[best], origin))
            best = i;
    return best;
}

Path rotated(const Path& ring, std::size_t start)
{
    Path result(ring.begin() + std::ptrdiff_t(start), ring.end());
    result.insert(result.end(), ring.begin(), ring.begin() + std::ptrdiff_t(start));
    return result;
}

Path ring_vertices(const Path& ring, double epsilon)
{
    const Path ordered = rotated(ring, farthest_from(ring, centroid_of(ring)));
    const std::size_t opposite = farthest_from(ordered, ordered.front());
    Path closed = ordered;
    closed.push_back(ordered.front());
    std::vector<std::size_t> indices = douglas_peucker(closed, 0, opposite, epsilon);
    const std::vector<std::size_t> tail = douglas_peucker(closed, opposite, closed.size() - 1, epsilon);
    indices.insert(indices.end(), tail.begin(), tail.end());
    Path vertices;
    for (const std::size_t index : indices)
        vertices.push_back(closed[index]);
    return vertices;
}

std::optional<std::size_t> weakest_vertex(const Path& vertices)
{
    std::optional<std::size_t> weakest;
    double weakest_turn = collinear_turn;
    for (std::ptrdiff_t i = 0; i < std::ptrdiff_t(vertices.size()); ++i) {
        const double turn = std::abs(turn_angle(ring_at(vertices, i - 1), ring_at(vertices, i), ring_at(vertices, i + 1)));
        if (turn < weakest_turn) {
            weakest_turn = turn;
            weakest = std::size_t(i);
        }
    }
    return weakest;
}

Path without_collinear(Path vertices)
{
    while (vertices.size() > 3) {
        const std::optional<std::size_t> weakest = weakest_vertex(vertices);
        if (!weakest)
            break;
        vertices.erase(vertices.begin() + std::ptrdiff_t(*weakest));
    }
    return vertices;
}

std::vector<double> vertex_turns(const Path& vertices)
{
    std::vector<double> turns;
    for (std::ptrdiff_t i = 0; i < std::ptrdiff_t(vertices.size()); ++i)
        turns.push_back(std::abs(turn_angle(ring_at(vertices, i - 1), ring_at(vertices, i), ring_at(vertices, i + 1))));
    return turns;
}

double distance_to_ring(QPointF point, const Path& vertices)
{
    double best = std::numeric_limits<double>::max();
    for (std::ptrdiff_t i = 0; i < std::ptrdiff_t(vertices.size()); ++i)
        best = std::min(best, point_segment_distance(point, ring_at(vertices, i), ring_at(vertices, i + 1)));
    return best;
}

bool fits_polygon(const Path& ring, const Path& vertices, double diagonal)
{
    double total = 0;
    double worst = 0;
    for (const QPointF& point : ring) {
        const double error = distance_to_ring(point, vertices);
        total += error;
        worst = std::max(worst, error);
    }
    return total / double(ring.size()) <= polygon_mean_error_fraction * diagonal
        && worst <= polygon_max_error_fraction * diagonal;
}

Path densified_ring(const Path& vertices, int segments)
{
    Path dense;
    for (std::ptrdiff_t i = 0; i < std::ptrdiff_t(vertices.size()); ++i) {
        const QPointF start = ring_at(vertices, i);
        const QPointF end = ring_at(vertices, i + 1);
        for (int step = 0; step < segments; ++step)
            dense.push_back(start + (end - start) * (double(step) / segments));
    }
    dense.push_back(vertices.front());
    return dense;
}

double snapped_angle(double angle)
{
    const double quarter = pi / 2;
    const double nearest = std::round(angle / quarter) * quarter;
    return std::abs(angle - nearest) <= axis_snap_angle ? nearest : angle;
}

QPointF rotate(QPointF point, double angle)
{
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    return { point.x() * cosine - point.y() * sine, point.x() * sine + point.y() * cosine };
}

double rectangle_orientation(const Path& corners)
{
    double sine_sum = 0;
    double cosine_sum = 0;
    for (std::ptrdiff_t i = 0; i < 4; ++i) {
        const QPointF edge = ring_at(corners, i + 1) - ring_at(corners, i);
        const double angle = std::atan2(edge.y(), edge.x());
        sine_sum += std::sin(4 * angle);
        cosine_sum += std::cos(4 * angle);
    }
    return snapped_angle(std::atan2(sine_sum, cosine_sum) / 4);
}

std::pair<double, double> outer_pair_means(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    return { (values[0] + values[1]) / 2, (values[2] + values[3]) / 2 };
}

Path ideal_rectangle(const Path& corners)
{
    const double angle = rectangle_orientation(corners);
    std::vector<double> along;
    std::vector<double> across;
    for (const QPointF& corner : corners) {
        const QPointF local = rotate(corner, -angle);
        along.push_back(local.x());
        across.push_back(local.y());
    }
    const auto [left, right] = outer_pair_means(along);
    const auto [top, bottom] = outer_pair_means(across);
    const QPointF center((left + right) / 2, (top + bottom) / 2);
    double half_width = (right - left) / 2;
    double half_height = (bottom - top) / 2;
    if (std::abs(half_width - half_height) <= square_snap_ratio * std::max(half_width, half_height)) {
        half_width = (half_width + half_height) / 2;
        half_height = half_width;
    }
    const Path local { center + QPointF(-half_width, -half_height), center + QPointF(half_width, -half_height),
        center + QPointF(half_width, half_height), center + QPointF(-half_width, half_height) };
    Path world;
    for (const QPointF& point : local)
        world.push_back(rotate(point, angle));
    return world;
}

std::optional<RecognizedShape> rectangle_from(const Path& corners)
{
    const std::vector<double> turns = vertex_turns(corners);
    const bool square_corners = std::ranges::all_of(turns,
        [](double turn) { return std::abs(turn - pi / 2) <= rectangle_turn_tolerance; });
    if (!square_corners)
        return std::nullopt;
    return RecognizedShape { ShapeKind::Rectangle, to_ink(densified_ring(ideal_rectangle(corners), edge_segments), 1) };
}

std::optional<RecognizedShape> triangle_from(const Path& corners)
{
    const std::vector<double> turns = vertex_turns(corners);
    const bool plausible = std::ranges::all_of(turns,
        [](double turn) { return turn >= min_triangle_turn && turn <= max_triangle_turn; });
    if (!plausible)
        return std::nullopt;
    return RecognizedShape { ShapeKind::Triangle, to_ink(densified_ring(corners, edge_segments + 2), 1) };
}

std::optional<RecognizedShape> polygon_from(const Path& ring, double diagonal)
{
    const Path vertices = without_collinear(ring_vertices(ring, polygon_epsilon_fraction * diagonal));
    if (vertices.size() != 3 && vertices.size() != 4)
        return std::nullopt;
    if (!fits_polygon(ring, vertices, diagonal))
        return std::nullopt;
    return vertices.size() == 4 ? rectangle_from(vertices) : triangle_from(vertices);
}

double principal_angle(const Path& ring, QPointF center)
{
    double xx = 0;
    double yy = 0;
    double xy = 0;
    for (const QPointF& point : ring) {
        const QPointF offset = point - center;
        xx += offset.x() * offset.x();
        yy += offset.y() * offset.y();
        xy += offset.x() * offset.y();
    }
    return 0.5 * std::atan2(2 * xy, xx - yy);
}

struct EllipseFit {
    QPointF center;
    double angle = 0;
    double radius_x = 0;
    double radius_y = 0;
};

EllipseFit fit_ellipse(const Path& ring)
{
    const QPointF mean = centroid_of(ring);
    const double angle = principal_angle(ring, mean);
    Path local;
    for (const QPointF& point : ring)
        local.push_back(rotate(point - mean, -angle));
    const QRectF extent = bounds_of(local);
    const QPointF center = mean + rotate(extent.center(), angle);
    return { center, angle, extent.width() / 2, extent.height() / 2 };
}

bool fits_ellipse(const Path& ring, const EllipseFit& fit)
{
    if (fit.radius_x < 1e-6 || fit.radius_y < 1e-6)
        return false;
    double total = 0;
    double worst = 0;
    for (const QPointF& point : ring) {
        const QPointF local = rotate(point - fit.center, -fit.angle);
        const double radius = std::hypot(local.x() / fit.radius_x, local.y() / fit.radius_y);
        total += std::abs(radius - 1);
        worst = std::max(worst, std::abs(radius - 1));
    }
    return total / double(ring.size()) <= ellipse_mean_error && worst <= ellipse_max_error;
}

EllipseFit snapped_ellipse(EllipseFit fit)
{
    const double ratio = std::min(fit.radius_x, fit.radius_y) / std::max(fit.radius_x, fit.radius_y);
    if (ratio >= circle_snap_ratio) {
        fit.radius_x = (fit.radius_x + fit.radius_y) / 2;
        fit.radius_y = fit.radius_x;
        fit.angle = 0;
    }
    fit.angle = snapped_angle(fit.angle);
    return fit;
}

Path ellipse_path(const EllipseFit& fit)
{
    Path path;
    for (int i = 0; i <= ellipse_points; ++i) {
        const double parameter = 2 * pi * i / ellipse_points;
        const QPointF local(fit.radius_x * std::cos(parameter), fit.radius_y * std::sin(parameter));
        path.push_back(fit.center + rotate(local, fit.angle));
    }
    return path;
}

std::optional<RecognizedShape> ellipse_from(const Path& ring)
{
    const EllipseFit fit = fit_ellipse(ring);
    if (!fits_ellipse(ring, fit))
        return std::nullopt;
    return RecognizedShape { ShapeKind::Ellipse, to_ink(ellipse_path(snapped_ellipse(fit)), 1) };
}

std::optional<RecognizedShape> closed_shape(const Path& path)
{
    const std::optional<Path> loop = closed_loop(path, recognize_gap_fraction);
    if (!loop || loop->size() < 4)
        return std::nullopt;
    const Path ring = closed_samples(*loop);
    const double turning = std::abs(total_turning(ring));
    if (turning < 1.6 * pi || turning > 2.4 * pi)
        return std::nullopt;
    const double diagonal = diagonal_of(ring);
    if (const auto polygon = polygon_from(ring, diagonal))
        return polygon;
    return ellipse_from(ring);
}

double max_chord_deviation(const Path& path)
{
    double worst = 0;
    for (const QPointF& point : path)
        worst = std::max(worst, point_segment_distance(point, path.front(), path.back()));
    return worst;
}

std::optional<RecognizedShape> line_shape(const Path& path)
{
    const double chord = distance(path.front(), path.back());
    if (chord < min_shape_size || path_length(simplify_open(path, line_simplify_fraction * chord)) > line_length_ratio * chord)
        return std::nullopt;
    if (max_chord_deviation(path) > line_deviation_fraction * chord)
        return std::nullopt;
    const Path line { path.front(), path.back() };
    return RecognizedShape { ShapeKind::Line, to_ink(resample(line, line_points), 1) };
}

Path smoothed(const Path& path)
{
    if (path.size() < 3)
        return path;
    Path result { path.front() };
    for (std::size_t i = 1; i + 1 < path.size(); ++i)
        result.push_back((path[i - 1] + path[i] * 2 + path[i + 1]) / 4);
    result.push_back(path.back());
    return result;
}

RecognizedShape with_pressure(RecognizedShape shape, float pressure)
{
    for (InkPoint& point : shape.points)
        point.pressure = pressure;
    return shape;
}

double polygon_area(const Path& polygon)
{
    double twice = 0;
    for (std::ptrdiff_t i = 0; i < std::ptrdiff_t(polygon.size()); ++i) {
        const QPointF current = ring_at(polygon, i);
        const QPointF next = ring_at(polygon, i + 1);
        twice += current.x() * next.y() - next.x() * current.y();
    }
    return std::abs(twice) / 2;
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

std::optional<Path> enclosing_outline(const Stroke& stroke)
{
    const Path path = to_path(stroke.points);
    if (stroke.kind == StrokeKind::Fill)
        return path.size() >= 3 ? std::optional(path) : std::nullopt;
    return closed_loop(path, fill_gap_fraction);
}

double inside_fraction(const Path& outline, const Path& points)
{
    const QPolygonF polygon(QList<QPointF>(outline.begin(), outline.end()));
    const auto inside = std::ranges::count_if(points,
        [&polygon](QPointF point) { return polygon.containsPoint(point, Qt::OddEvenFill); });
    return double(inside) / double(points.size());
}

bool same_path(const std::vector<InkPoint>& first, const std::vector<InkPoint>& second)
{
    return first.size() == second.size() && std::ranges::equal(first, second,
        [](const InkPoint& left, const InkPoint& right) { return left.x == right.x && left.y == right.y; });
}

std::optional<Path> smallest_enclosing(const std::vector<Stroke>& strokes, const std::vector<InkPoint>& scribble)
{
    const Path points = to_path(scribble);
    std::optional<Path> best;
    double best_area = std::numeric_limits<double>::max();
    for (const Stroke& stroke : strokes) {
        if (same_path(stroke.points, scribble))
            continue;
        const std::optional<Path> outline = enclosing_outline(stroke);
        if (!outline || inside_fraction(*outline, points) < fill_inside_fraction)
            continue;
        const double area = polygon_area(*outline);
        if (area >= min_fill_area && area < best_area) {
            best_area = area;
            best = outline;
        }
    }
    return best;
}

}

std::optional<RecognizedShape> recognize_shape(const std::vector<InkPoint>& points)
{
    if (points.size() < 3)
        return std::nullopt;
    const Path path = to_path(points);
    if (diagonal_of(path) < min_shape_size || is_scribble(points))
        return std::nullopt;
    const float pressure = average_pressure(points);
    const Path smooth = smoothed(smoothed(path));
    if (const auto line = line_shape(smooth))
        return with_pressure(*line, pressure);
    if (const auto shape = closed_shape(smooth))
        return with_pressure(*shape, pressure);
    return std::nullopt;
}

bool is_scribble(const std::vector<InkPoint>& points)
{
    if (points.size() < 6)
        return false;
    const Path path = to_path(points);
    const double diagonal = diagonal_of(path);
    if (diagonal <= 0 || path_length(path) < scribble_length_ratio * diagonal)
        return false;
    const Path simplified = simplify_open(path, scribble_epsilon_fraction * diagonal);
    return sharp_turns(simplified, scribble_turn) >= scribble_min_turns;
}

std::optional<std::vector<InkPoint>> scribble_fill_region(const std::vector<Stroke>& page_strokes,
    const std::vector<InkPoint>& scribble)
{
    if (scribble.size() < 3)
        return std::nullopt;
    if (const std::optional<Path> outline = smallest_enclosing(page_strokes, scribble))
        return to_ink(*outline, 1);
    const Path hull = convex_hull(to_path(scribble));
    if (hull.size() < 3 || polygon_area(hull) < min_fill_area)
        return std::nullopt;
    return to_ink(hull, 1);
}
