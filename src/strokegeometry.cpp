#include "strokegeometry.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace {

constexpr float min_radius = 0.05f;
constexpr float min_point_distance = 1e-3f;
constexpr float pressure_smoothing = 0.45f;
constexpr double two_pi = 2.0 * std::numbers::pi;
constexpr int min_disc_segments = 8;
constexpr int max_disc_segments = 64;

float clamp_pressure(float pressure)
{
    if (!std::isfinite(pressure))
        return 1.0f;
    return std::clamp(pressure, 0.0f, 1.0f);
}

double max_angle_step(float radius, float tolerance)
{
    const double ratio = 1.0 - static_cast<double>(tolerance) / std::max(radius, min_radius);
    const double step = 2.0 * std::acos(std::clamp(ratio, -1.0, 1.0));
    return std::clamp(step, two_pi / max_disc_segments, two_pi / min_disc_segments);
}

std::vector<InkVertex> append_fan(std::vector<InkVertex> vertices, InkPoint center, float radius, double start_angle,
    double sweep, int segments)
{
    const double step = sweep / segments;
    const double step_cos = std::cos(step);
    const double step_sin = std::sin(step);
    double offset_x = radius * std::cos(start_angle);
    double offset_y = radius * std::sin(start_angle);
    for (int i = 0; i < segments; ++i) {
        const double next_x = offset_x * step_cos - offset_y * step_sin;
        const double next_y = offset_x * step_sin + offset_y * step_cos;
        vertices.push_back({center.x, center.y});
        vertices.push_back({static_cast<float>(center.x + offset_x), static_cast<float>(center.y + offset_y)});
        vertices.push_back({static_cast<float>(center.x + next_x), static_cast<float>(center.y + next_y)});
        offset_x = next_x;
        offset_y = next_y;
    }
    return vertices;
}

std::vector<InkVertex> append_disc(std::vector<InkVertex> vertices, InkPoint center, float radius, float tolerance)
{
    const int segments = static_cast<int>(std::ceil(two_pi / max_angle_step(radius, tolerance)));
    return append_fan(std::move(vertices), center, radius, 0.0, two_pi, segments);
}

std::vector<InkVertex> append_join(std::vector<InkVertex> vertices, const TessTail& tail, float dir_x, float dir_y,
    float tolerance)
{
    const double cross = tail.dir_x * dir_y - tail.dir_y * dir_x;
    const double dot = tail.dir_x * dir_x + tail.dir_y * dir_y;
    const double sweep = std::atan2(cross, dot);
    if (std::abs(sweep) < 1e-4)
        return vertices;
    const double side = cross > 0 ? -1.0 : 1.0;
    const double start_angle = std::atan2(side * tail.dir_x, side * -tail.dir_y);
    const int segments = std::max(1, static_cast<int>(std::ceil(std::abs(sweep) / max_angle_step(tail.radius, tolerance))));
    return append_fan(std::move(vertices), tail.last, tail.radius, start_angle, sweep, segments);
}

std::vector<InkVertex> append_quad(std::vector<InkVertex> vertices, const TessTail& tail, const InkPoint& point,
    float radius, float dir_x, float dir_y)
{
    const float normal_x = -dir_y;
    const float normal_y = dir_x;
    const InkVertex start_left {tail.last.x + normal_x * tail.radius, tail.last.y + normal_y * tail.radius};
    const InkVertex start_right {tail.last.x - normal_x * tail.radius, tail.last.y - normal_y * tail.radius};
    const InkVertex end_left {point.x + normal_x * radius, point.y + normal_y * radius};
    const InkVertex end_right {point.x - normal_x * radius, point.y - normal_y * radius};
    vertices.insert(vertices.end(), {start_left, start_right, end_left, end_left, start_right, end_right});
    return vertices;
}

bool finite_point(const InkPoint& point)
{
    return std::isfinite(point.x) && std::isfinite(point.y);
}

constexpr float min_ring_spacing = 0.05f;
constexpr double degenerate_turn = 1e-9;

struct EarRing {
    std::vector<InkVertex> ring;
    std::vector<int> prev;
    std::vector<int> next;
    int remaining = 0;
    std::vector<InkVertex> triangles;
};

double turn_of(InkVertex origin, InkVertex first, InkVertex second)
{
    return (static_cast<double>(first.x) - origin.x) * (static_cast<double>(second.y) - origin.y)
        - (static_cast<double>(first.y) - origin.y) * (static_cast<double>(second.x) - origin.x);
}

double ring_area(const std::vector<InkVertex>& ring)
{
    double twice = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const InkVertex& from = ring[i];
        const InkVertex& to = ring[(i + 1) % ring.size()];
        twice += static_cast<double>(from.x) * to.y - static_cast<double>(to.x) * from.y;
    }
    return twice / 2.0;
}

bool same_vertex(InkVertex first, InkVertex second)
{
    return first.x == second.x && first.y == second.y;
}

bool far_enough(InkVertex first, InkVertex second)
{
    return std::hypot(first.x - second.x, first.y - second.y) >= min_ring_spacing;
}

std::vector<InkVertex> cleaned_ring(const std::vector<InkPoint>& outline)
{
    std::vector<InkVertex> ring;
    ring.reserve(outline.size());
    for (const InkPoint& point : outline) {
        const InkVertex vertex {point.x, point.y};
        if (finite_point(point) && (ring.empty() || far_enough(ring.back(), vertex)))
            ring.push_back(vertex);
    }
    while (ring.size() > 1 && !far_enough(ring.front(), ring.back()))
        ring.pop_back();
    if (ring_area(ring) < 0)
        std::reverse(ring.begin(), ring.end());
    return ring;
}

EarRing make_ear_ring(std::vector<InkVertex> ring)
{
    EarRing ears;
    const int count = static_cast<int>(ring.size());
    ears.ring = std::move(ring);
    ears.remaining = count;
    ears.prev.resize(static_cast<std::size_t>(count));
    ears.next.resize(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        ears.prev[static_cast<std::size_t>(i)] = (i + count - 1) % count;
        ears.next[static_cast<std::size_t>(i)] = (i + 1) % count;
    }
    ears.triangles.reserve(static_cast<std::size_t>(std::max(count - 2, 0)) * 3);
    return ears;
}

InkVertex ring_at(const EarRing& ears, int index)
{
    return ears.ring[static_cast<std::size_t>(index)];
}

double turn_at(const EarRing& ears, int index)
{
    return turn_of(ring_at(ears, ears.prev[static_cast<std::size_t>(index)]), ring_at(ears, index),
        ring_at(ears, ears.next[static_cast<std::size_t>(index)]));
}

bool inside_triangle(InkVertex point, InkVertex first, InkVertex second, InkVertex third)
{
    return turn_of(first, second, point) >= 0 && turn_of(second, third, point) >= 0 && turn_of(third, first, point) >= 0;
}

bool is_ear(const EarRing& ears, int index)
{
    if (turn_at(ears, index) <= degenerate_turn)
        return false;
    const int before = ears.prev[static_cast<std::size_t>(index)];
    const int after = ears.next[static_cast<std::size_t>(index)];
    const InkVertex first = ring_at(ears, before);
    const InkVertex second = ring_at(ears, index);
    const InkVertex third = ring_at(ears, after);
    for (int probe = ears.next[static_cast<std::size_t>(after)]; probe != before; probe = ears.next[static_cast<std::size_t>(probe)]) {
        const InkVertex point = ring_at(ears, probe);
        if (same_vertex(point, first) || same_vertex(point, second) || same_vertex(point, third))
            continue;
        if (inside_triangle(point, first, second, third))
            return false;
    }
    return true;
}

EarRing clipped(EarRing ears, int index, bool keep)
{
    const int before = ears.prev[static_cast<std::size_t>(index)];
    const int after = ears.next[static_cast<std::size_t>(index)];
    if (keep)
        ears.triangles.insert(ears.triangles.end(), {ring_at(ears, before), ring_at(ears, index), ring_at(ears, after)});
    ears.next[static_cast<std::size_t>(before)] = after;
    ears.prev[static_cast<std::size_t>(after)] = before;
    --ears.remaining;
    return ears;
}

int convex_after(const EarRing& ears, int start)
{
    int index = start;
    for (int step = 0; step < ears.remaining; ++step) {
        if (turn_at(ears, index) > degenerate_turn)
            return index;
        index = ears.next[static_cast<std::size_t>(index)];
    }
    return -1;
}

EarRing clip_all(EarRing ears)
{
    int current = 0;
    int misses = 0;
    while (ears.remaining > 3) {
        const int after = ears.next[static_cast<std::size_t>(current)];
        if (std::abs(turn_at(ears, current)) <= degenerate_turn || is_ear(ears, current)) {
            ears = clipped(std::move(ears), current, std::abs(turn_at(ears, current)) > degenerate_turn);
            current = after;
            misses = 0;
            continue;
        }
        current = after;
        if (++misses <= ears.remaining)
            continue;
        const int forced = convex_after(ears, current);
        if (forced < 0)
            return ears;
        current = ears.next[static_cast<std::size_t>(forced)];
        ears = clipped(std::move(ears), forced, true);
        misses = 0;
    }
    if (ears.remaining == 3 && std::abs(turn_at(ears, current)) > degenerate_turn)
        ears = clipped(std::move(ears), current, true);
    return ears;
}

std::uint64_t mix_hash(std::uint64_t hash, std::uint64_t value)
{
    hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
    return hash * 0x100000001b3ULL;
}

std::uint64_t point_bits(const InkPoint& point)
{
    return (static_cast<std::uint64_t>(std::bit_cast<std::uint32_t>(point.x)) << 32)
        | std::bit_cast<std::uint32_t>(point.y);
}

std::uint64_t stroke_signature(const Stroke& stroke)
{
    std::uint64_t hash = mix_hash(stroke.id, stroke.points.size());
    hash = mix_hash(hash, stroke.argb);
    hash = mix_hash(hash, std::bit_cast<std::uint32_t>(stroke.width));
    hash = mix_hash(hash, static_cast<std::uint64_t>(stroke.kind));
    if (stroke.points.empty())
        return hash;
    hash = mix_hash(hash, point_bits(stroke.points.front()));
    return mix_hash(hash, point_bits(stroke.points.back()));
}

bool is_hidden(const std::vector<std::uint64_t>& hidden, std::uint64_t id)
{
    return std::find(hidden.begin(), hidden.end(), id) != hidden.end();
}

std::vector<InkVertex> append_dash(std::vector<InkVertex> vertices, QPointF from, QPointF to, double dash, double phase)
{
    const QPointF delta = to - from;
    const double length = std::hypot(delta.x(), delta.y());
    double position = 0;
    while (position < length) {
        const double cycle = std::fmod(phase + position, 2.0 * dash);
        const double run = std::min((cycle < dash ? dash : 2.0 * dash) - cycle, length - position);
        if (cycle < dash) {
            const QPointF start = from + delta * (position / length);
            const QPointF end = from + delta * ((position + run) / length);
            vertices.push_back({static_cast<float>(start.x()), static_cast<float>(start.y())});
            vertices.push_back({static_cast<float>(end.x()), static_cast<float>(end.y())});
        }
        position += std::max(run, 1e-9);
    }
    return vertices;
}

TessStep extend_step(TessStep step, const InkPoint& point, const TessStyle& style)
{
    const TessTail tail = step.tail;
    std::vector<InkVertex> vertices = std::move(step.vertices);
    if (!finite_point(point))
        return {tail, std::move(vertices)};
    const float radius = stroke_radius(style.width, point.pressure, style.pressure_sensitive);
    if (tail.count == 0)
        return {{1, point, radius, 0, 0}, append_disc(std::move(vertices), point, radius, style.tolerance)};
    const float delta_x = point.x - tail.last.x;
    const float delta_y = point.y - tail.last.y;
    const float length = std::hypot(delta_x, delta_y);
    if (length < min_point_distance)
        return {tail, std::move(vertices)};
    const float dir_x = delta_x / length;
    const float dir_y = delta_y / length;
    if (tail.count >= 2)
        vertices = append_join(std::move(vertices), tail, dir_x, dir_y, style.tolerance);
    vertices = append_quad(std::move(vertices), tail, point, radius, dir_x, dir_y);
    return {{tail.count + 1, point, radius, dir_x, dir_y}, std::move(vertices)};
}

}

float stroke_radius(float width, float pressure, bool pressure_sensitive)
{
    const float scale = pressure_sensitive ? clamp_pressure(pressure) : 1.0f;
    return std::max(width * scale / 2.0f, min_radius);
}

float pen_pressure(float raw)
{
    return 0.3f + 0.7f * clamp_pressure(raw);
}

float smooth_pressure(float previous, float raw)
{
    return previous + (clamp_pressure(raw) - previous) * pressure_smoothing;
}

TessStyle style_of(const Stroke& stroke)
{
    return {stroke.width, stroke.kind == StrokeKind::Pen, TessStyle {}.tolerance};
}

TessStep tessellate_append(TessTail tail, const InkPoint& point, const TessStyle& style)
{
    return extend_step({tail, {}}, point, style);
}

std::vector<InkVertex> tessellate_cap(const TessTail& tail, const TessStyle& style)
{
    if (tail.count < 2)
        return {};
    return append_disc({}, tail.last, tail.radius, style.tolerance);
}

std::vector<InkVertex> tessellate_points(const std::vector<InkPoint>& points, const TessStyle& style)
{
    TessStep step;
    step.vertices.reserve(points.size() * 12 + 64);
    for (const InkPoint& point : points)
        step = extend_step(std::move(step), point, style);
    const std::vector<InkVertex> cap = tessellate_cap(step.tail, style);
    step.vertices.insert(step.vertices.end(), cap.begin(), cap.end());
    return std::move(step.vertices);
}

std::vector<InkVertex> tessellate_stroke(const Stroke& stroke)
{
    if (stroke.kind == StrokeKind::Fill)
        return triangulate_polygon(stroke.points);
    return tessellate_points(stroke.points, style_of(stroke));
}

std::vector<InkVertex> triangulate_polygon(const std::vector<InkPoint>& outline)
{
    std::vector<InkVertex> ring = cleaned_ring(outline);
    if (ring.size() < 3)
        return {};
    return clip_all(make_ear_ring(std::move(ring))).triangles;
}

double polygon_area(const std::vector<InkPoint>& outline)
{
    std::vector<InkVertex> ring;
    ring.reserve(outline.size());
    for (const InkPoint& point : outline)
        ring.push_back({point.x, point.y});
    return std::abs(ring_area(ring));
}

double triangles_area(const std::vector<InkVertex>& triangles)
{
    double area = 0;
    for (std::size_t i = 0; i + 2 < triangles.size(); i += 3)
        area += std::abs(turn_of(triangles[i], triangles[i + 1], triangles[i + 2])) / 2.0;
    return area;
}

PageLayout layout_pages(const std::vector<QSizeF>& sizes_pt, double zoom, double viewport_width)
{
    double widest = 0;
    for (const QSizeF& size : sizes_pt)
        widest = std::max(widest, size.width() * zoom);
    const double content_width = std::max(viewport_width, widest + 2.0 * page_gap);
    PageLayout layout;
    layout.rects.reserve(sizes_pt.size());
    double top = page_gap;
    for (const QSizeF& size : sizes_pt) {
        const QSizeF scaled = size * zoom;
        layout.rects.emplace_back(QPointF((content_width - scaled.width()) / 2.0, top), scaled);
        top += scaled.height() + page_gap;
    }
    layout.content_size = QSizeF(content_width, top);
    return layout;
}

double fit_width_zoom(const std::vector<QSizeF>& sizes_pt, double viewport_width)
{
    double widest = 0;
    for (const QSizeF& size : sizes_pt)
        widest = std::max(widest, size.width());
    if (widest <= 0 || viewport_width <= 2.0 * page_gap)
        return 1.0;
    return (viewport_width - 2.0 * page_gap) / widest;
}

int page_at(const PageLayout& layout, QPointF content_point)
{
    const auto found = std::find_if(layout.rects.begin(), layout.rects.end(),
        [content_point](const QRectF& rect) { return rect.contains(content_point); });
    if (found == layout.rects.end())
        return -1;
    return static_cast<int>(found - layout.rects.begin());
}

int page_nearest(const PageLayout& layout, double content_y)
{
    if (layout.rects.empty())
        return -1;
    const auto after = std::upper_bound(layout.rects.begin(), layout.rects.end(), content_y,
        [](double value, const QRectF& rect) { return value < rect.top(); });
    if (after == layout.rects.begin())
        return 0;
    return static_cast<int>(after - layout.rects.begin()) - 1;
}

QPointF content_to_page(const PageLayout& layout, int page, double zoom, QPointF content_point)
{
    return (content_point - layout.rects.at(static_cast<std::size_t>(page)).topLeft()) / zoom;
}

QPointF page_to_content(const PageLayout& layout, int page, double zoom, QPointF page_point)
{
    return layout.rects.at(static_cast<std::size_t>(page)).topLeft() + page_point * zoom;
}

std::vector<StrokeChunk> chunk_strokes(const std::vector<Stroke>& strokes, const std::vector<std::uint64_t>& hidden)
{
    std::vector<StrokeChunk> chunks;
    StrokeChunk current;
    for (std::size_t i = 0; i < strokes.size(); ++i) {
        const Stroke& stroke = strokes[i];
        if (is_hidden(hidden, stroke.id))
            continue;
        current.indices.push_back(static_cast<int>(i));
        current.key = mix_hash(current.key, stroke_signature(stroke));
        if (stroke.id % chunk_period != chunk_period - 1 && current.indices.size() < chunk_max)
            continue;
        chunks.push_back(std::move(current));
        current = {};
    }
    if (!current.indices.empty())
        chunks.push_back(std::move(current));
    return chunks;
}

std::vector<InkVertex> dashed_lines(const std::vector<QPointF>& polyline, double dash, bool closed)
{
    std::vector<InkVertex> vertices;
    if (polyline.size() < 2 || dash <= 0)
        return vertices;
    double phase = 0;
    const std::size_t segments = closed ? polyline.size() : polyline.size() - 1;
    for (std::size_t i = 0; i < segments; ++i) {
        const QPointF from = polyline[i];
        const QPointF to = polyline[(i + 1) % polyline.size()];
        vertices = append_dash(std::move(vertices), from, to, dash, phase);
        phase += std::hypot(to.x() - from.x(), to.y() - from.y());
    }
    return vertices;
}
