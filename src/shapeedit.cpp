#include "shaperecognition.h"

#include <QLineF>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace {

constexpr double pi = std::numbers::pi;
constexpr int ellipse_points = 64;
constexpr int rectangle_edge_segments = 8;
constexpr int triangle_edge_segments = 10;
constexpr int line_points = 32;
constexpr double line_axis_snap = 4.0 * pi / 180.0;

using Path = std::vector<QPointF>;

double distance(QPointF first, QPointF second)
{
    return std::hypot(first.x() - second.x(), first.y() - second.y());
}

double length_of(QPointF vector)
{
    return std::hypot(vector.x(), vector.y());
}

double cross(QPointF first, QPointF second)
{
    return first.x() * second.y() - first.y() * second.x();
}

std::size_t expected_anchors(ShapeKind kind)
{
    switch (kind) {
    case ShapeKind::Rectangle:
        return 4;
    case ShapeKind::Ellipse:
    case ShapeKind::Triangle:
        return 3;
    case ShapeKind::Line:
        break;
    }
    return 2;
}

bool well_formed(const ShapeGeometry& geometry)
{
    return geometry.anchors.size() == expected_anchors(geometry.kind);
}

std::vector<InkPoint> to_ink(const Path& path, float pressure)
{
    std::vector<InkPoint> points;
    points.reserve(path.size());
    for (const QPointF& point : path)
        points.push_back({ float(point.x()), float(point.y()), pressure });
    return points;
}

Path line_path(QPointF start, QPointF end)
{
    Path path;
    for (int i = 0; i < line_points; ++i)
        path.push_back(start + (end - start) * (double(i) / (line_points - 1)));
    return path;
}

Path ring_path(const Path& vertices, int segments)
{
    Path path;
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        const QPointF start = vertices[i];
        const QPointF end = vertices[(i + 1) % vertices.size()];
        for (int step = 0; step < segments; ++step)
            path.push_back(start + (end - start) * (double(step) / segments));
    }
    path.push_back(vertices.front());
    return path;
}

Path ellipse_path(const Path& anchors)
{
    const QPointF center = anchors[0];
    const QPointF first_axis = anchors[1] - center;
    const QPointF second_axis = anchors[2] - center;
    Path path;
    for (int i = 0; i <= ellipse_points; ++i) {
        const double parameter = 2 * pi * i / ellipse_points;
        path.push_back(center + first_axis * std::cos(parameter) + second_axis * std::sin(parameter));
    }
    return path;
}

QPointF nearest_on_segment(QPointF point, QPointF start, QPointF end)
{
    const QPointF direction = end - start;
    const double length_squared = QPointF::dotProduct(direction, direction);
    if (length_squared < 1e-12)
        return start;
    const double along = std::clamp(QPointF::dotProduct(point - start, direction) / length_squared, 0.0, 1.0);
    return start + direction * along;
}

Path path_of(const std::vector<InkPoint>& points)
{
    Path path;
    path.reserve(points.size());
    for (const InkPoint& point : points)
        path.emplace_back(point.x, point.y);
    return path;
}

Path snap_targets(const std::vector<Stroke>& strokes)
{
    Path targets;
    for (const Stroke& stroke : strokes) {
        if (stroke.kind == StrokeKind::Fill || stroke.points.empty())
            continue;
        if (!stroke.shape || !well_formed(*stroke.shape)) {
            targets.emplace_back(stroke.points.front().x, stroke.points.front().y);
            targets.emplace_back(stroke.points.back().x, stroke.points.back().y);
            continue;
        }
        const Path& anchors = stroke.shape->anchors;
        if (stroke.shape->kind == ShapeKind::Ellipse)
            targets.push_back(anchors.front());
        else
            targets.insert(targets.end(), anchors.begin(), anchors.end());
    }
    return targets;
}

std::vector<Path> snap_paths(const std::vector<Stroke>& strokes)
{
    std::vector<Path> paths;
    for (const Stroke& stroke : strokes) {
        if (stroke.kind == StrokeKind::Fill || stroke.points.size() < 2)
            continue;
        const bool shaped = stroke.shape && well_formed(*stroke.shape);
        paths.push_back(path_of(shaped ? shape_points(*stroke.shape, 1) : stroke.points));
    }
    return paths;
}

std::optional<QPointF> nearest_target(QPointF anchor, const Path& targets, double tolerance)
{
    std::optional<QPointF> best;
    double best_distance = tolerance;
    for (const QPointF& target : targets) {
        const double gap = distance(anchor, target);
        if (gap <= best_distance) {
            best_distance = gap;
            best = target;
        }
    }
    return best;
}

std::optional<QPointF> nearest_on_paths(QPointF anchor, const std::vector<Path>& paths, double tolerance)
{
    std::optional<QPointF> best;
    double best_distance = tolerance;
    for (const Path& path : paths) {
        for (std::size_t i = 1; i < path.size(); ++i) {
            const QPointF candidate = nearest_on_segment(anchor, path[i - 1], path[i]);
            const double gap = distance(anchor, candidate);
            if (gap <= best_distance) {
                best_distance = gap;
                best = candidate;
            }
        }
    }
    return best;
}

std::optional<QPointF> along_line_hit(QPointF anchor, QPointF other, const std::vector<Path>& paths, double tolerance)
{
    const QLineF line(other, anchor);
    if (line.length() < 1e-9)
        return std::nullopt;
    std::optional<QPointF> best;
    double best_distance = tolerance;
    for (const Path& path : paths) {
        for (std::size_t i = 1; i < path.size(); ++i) {
            QPointF hit;
            if (line.intersects(QLineF(path[i - 1], path[i]), &hit) == QLineF::NoIntersection)
                continue;
            const double gap = distance(anchor, hit);
            if (distance(nearest_on_segment(hit, path[i - 1], path[i]), hit) > 1e-6 || gap > best_distance)
                continue;
            best_distance = gap;
            best = hit;
        }
    }
    return best;
}

QPointF axis_snapped(QPointF fixed, QPointF moving)
{
    const QPointF direction = moving - fixed;
    const double angle = std::atan2(direction.y(), direction.x());
    const double nearest = std::round(angle / (pi / 2)) * (pi / 2);
    if (std::abs(angle - nearest) > line_axis_snap)
        return moving;
    const double length = length_of(direction);
    return fixed + QPointF(std::cos(nearest), std::sin(nearest)) * length;
}

ShapeGeometry snap_line(ShapeGeometry geometry, const Path& targets, const std::vector<Path>& paths, double tolerance)
{
    Path& ends = geometry.anchors;
    const std::optional<QPointF> start_target = nearest_target(ends[0], targets, tolerance);
    const std::optional<QPointF> end_target = nearest_target(ends[1], targets, tolerance);
    ends[0] = start_target.value_or(ends[0]);
    ends[1] = end_target.value_or(ends[1]);
    if (start_target && end_target)
        return geometry;
    if (end_target)
        ends[0] = axis_snapped(ends[1], ends[0]);
    else
        ends[1] = axis_snapped(ends[0], ends[1]);
    if (!start_target)
        ends[0] = along_line_hit(ends[0], ends[1], paths, tolerance).value_or(nearest_on_paths(ends[0], paths, tolerance).value_or(ends[0]));
    if (!end_target)
        ends[1] = along_line_hit(ends[1], ends[0], paths, tolerance).value_or(nearest_on_paths(ends[1], paths, tolerance).value_or(ends[1]));
    return geometry;
}

ShapeGeometry translated(ShapeGeometry geometry, QPointF offset)
{
    for (QPointF& anchor : geometry.anchors)
        anchor += offset;
    return geometry;
}

ShapeGeometry snap_rigid(ShapeGeometry geometry, const Path& anchors, const Path& targets, double tolerance)
{
    std::optional<QPointF> best_offset;
    double best_distance = tolerance;
    for (const QPointF& anchor : anchors) {
        const std::optional<QPointF> target = nearest_target(anchor, targets, tolerance);
        if (target && distance(anchor, *target) <= best_distance) {
            best_distance = distance(anchor, *target);
            best_offset = *target - anchor;
        }
    }
    return best_offset ? translated(std::move(geometry), *best_offset) : geometry;
}

ShapeGeometry snap_vertices(ShapeGeometry geometry, const Path& targets, double tolerance)
{
    for (QPointF& anchor : geometry.anchors)
        anchor = nearest_target(anchor, targets, tolerance).value_or(anchor);
    return geometry;
}

QPointF unit_or(QPointF vector, QPointF fallback)
{
    const double length = length_of(vector);
    return length < 1e-9 ? fallback : vector / length;
}

struct Frame {
    QPointF origin;
    QPointF first;
    QPointF second;
};

Frame rectangle_frame(const Path& corners)
{
    const QPointF first = unit_or(corners[1] - corners[0], QPointF(1, 0));
    const QPointF perpendicular(-first.y(), first.x());
    const QPointF side = corners[3] - corners[0];
    const QPointF fallback = QPointF::dotProduct(side, perpendicular) < 0 ? -perpendicular : perpendicular;
    QPointF second = unit_or(side, fallback);
    if (std::abs(cross(first, second)) < 1e-6)
        second = fallback;
    return { corners[0], first, second };
}

QPointF to_frame(const Frame& frame, QPointF point)
{
    const QPointF offset = point - frame.origin;
    const double determinant = cross(frame.first, frame.second);
    return { cross(offset, frame.second) / determinant, cross(frame.first, offset) / determinant };
}

QPointF from_frame(const Frame& frame, QPointF local)
{
    return frame.origin + frame.first * local.x() + frame.second * local.y();
}

bool on_left_side(int corner)
{
    return corner == 0 || corner == 3;
}

bool on_top_side(int corner)
{
    return corner < 2;
}

ShapeGeometry move_rectangle_corner(ShapeGeometry geometry, int corner, QPointF target)
{
    const Frame frame = rectangle_frame(geometry.anchors);
    Path local;
    for (const QPointF& anchor : geometry.anchors)
        local.push_back(to_frame(frame, anchor));
    const QPointF dragged = to_frame(frame, target);
    for (int i = 0; i < 4; ++i) {
        if (on_left_side(i) == on_left_side(corner))
            local[std::size_t(i)].setX(dragged.x());
        if (on_top_side(i) == on_top_side(corner))
            local[std::size_t(i)].setY(dragged.y());
    }
    for (std::size_t i = 0; i < 4; ++i)
        geometry.anchors[i] = from_frame(frame, local[i]);
    return geometry;
}

ShapeGeometry move_ellipse_handle(ShapeGeometry geometry, int handle, QPointF target)
{
    const QPointF center = geometry.anchors[0];
    const std::size_t axis_anchor = handle % 2 == 0 ? 1 : 2;
    const QPointF axis = geometry.anchors[axis_anchor] - center;
    const double sign = handle < 2 ? 1.0 : -1.0;
    const QPointF opposite = center - axis * sign;
    const QPointF direction = unit_or(axis * sign, QPointF(1, 0));
    const double span = std::max(QPointF::dotProduct(target - opposite, direction), 1.0);
    const QPointF new_center = opposite + direction * (span / 2);
    const QPointF other_axis = geometry.anchors[3 - axis_anchor] - center;
    geometry.anchors[0] = new_center;
    geometry.anchors[axis_anchor] = new_center + direction * (span / 2) * sign;
    geometry.anchors[3 - axis_anchor] = new_center + other_axis;
    return geometry;
}

}

std::vector<InkPoint> shape_points(const ShapeGeometry& geometry, float pressure)
{
    if (!well_formed(geometry))
        return to_ink(geometry.anchors, pressure);
    switch (geometry.kind) {
    case ShapeKind::Rectangle:
        return to_ink(ring_path(geometry.anchors, rectangle_edge_segments), pressure);
    case ShapeKind::Triangle:
        return to_ink(ring_path(geometry.anchors, triangle_edge_segments), pressure);
    case ShapeKind::Ellipse:
        return to_ink(ellipse_path(geometry.anchors), pressure);
    case ShapeKind::Line:
        break;
    }
    return to_ink(line_path(geometry.anchors[0], geometry.anchors[1]), pressure);
}

ShapeGeometry snap_shape_to_strokes(ShapeGeometry geometry, const std::vector<Stroke>& page_strokes, float tolerance_pt)
{
    if (!well_formed(geometry))
        return geometry;
    const Path targets = snap_targets(page_strokes);
    switch (geometry.kind) {
    case ShapeKind::Rectangle: {
        const Path corners = geometry.anchors;
        return snap_rigid(std::move(geometry), corners, targets, tolerance_pt);
    }
    case ShapeKind::Ellipse: {
        const Path center { geometry.anchors.front() };
        return snap_rigid(std::move(geometry), center, targets, tolerance_pt);
    }
    case ShapeKind::Triangle:
        return snap_vertices(std::move(geometry), targets, tolerance_pt);
    case ShapeKind::Line:
        break;
    }
    return snap_line(std::move(geometry), targets, snap_paths(page_strokes), tolerance_pt);
}

ShapeGeometry move_shape_anchor(ShapeGeometry geometry, int anchor_index, QPointF target)
{
    if (!well_formed(geometry) || anchor_index < 0 || anchor_index >= int(shape_handles(geometry).size()))
        return geometry;
    switch (geometry.kind) {
    case ShapeKind::Rectangle:
        return move_rectangle_corner(std::move(geometry), anchor_index, target);
    case ShapeKind::Ellipse:
        return move_ellipse_handle(std::move(geometry), anchor_index, target);
    case ShapeKind::Line:
    case ShapeKind::Triangle:
        break;
    }
    geometry.anchors[std::size_t(anchor_index)] = target;
    return geometry;
}

std::vector<QPointF> shape_handles(const ShapeGeometry& geometry)
{
    if (!well_formed(geometry))
        return {};
    if (geometry.kind != ShapeKind::Ellipse)
        return geometry.anchors;
    const QPointF center = geometry.anchors[0];
    const QPointF first_axis = geometry.anchors[1] - center;
    const QPointF second_axis = geometry.anchors[2] - center;
    return { center + first_axis, center + second_axis, center - first_axis, center - second_axis };
}

Stroke transform_stroke(Stroke stroke, const QTransform& transform)
{
    for (InkPoint& point : stroke.points) {
        const QPointF mapped = transform.map(QPointF(point.x, point.y));
        point.x = float(mapped.x());
        point.y = float(mapped.y());
    }
    if (stroke.shape)
        for (QPointF& anchor : stroke.shape->anchors)
            anchor = transform.map(anchor);
    if (stroke.kind != StrokeKind::Fill)
        stroke.width = float(stroke.width * std::sqrt(std::abs(transform.determinant())));
    return stroke;
}
