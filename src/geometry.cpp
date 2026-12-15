#include "geometry.h"

#include <QLineF>
#include <algorithm>
#include <cmath>

namespace {

QPointF to_qpoint(const InkPoint& point)
{
    return { point.x, point.y };
}

double dot(QPointF first, QPointF second)
{
    return first.x() * second.x() + first.y() * second.y();
}

bool segments_intersect(QPointF first_start, QPointF first_end, QPointF second_start, QPointF second_end)
{
    QPointF unused;
    return QLineF(first_start, first_end).intersects(QLineF(second_start, second_end), &unused)
        == QLineF::BoundedIntersection;
}

QRectF segment_bounds(QPointF start, QPointF end, double radius)
{
    const double reach = std::max(radius, 0.01);
    return QRectF(start, end).normalized().adjusted(-reach, -reach, reach, reach);
}

QPolygonF polygon_of(const Stroke& stroke)
{
    QPolygonF polygon;
    polygon.reserve(qsizetype(stroke.points.size()));
    for (const auto& point : stroke.points)
        polygon.append(to_qpoint(point));
    return polygon;
}

bool fill_hit_by_segment(const Stroke& stroke, QPointF start, QPointF end, double radius)
{
    const QPolygonF polygon = polygon_of(stroke);
    if (polygon.containsPoint(start, Qt::OddEvenFill) || polygon.containsPoint(end, Qt::OddEvenFill))
        return true;
    for (qsizetype i = 0; i < polygon.size(); ++i) {
        const QPointF next = polygon[(i + 1) % polygon.size()];
        if (segment_segment_distance(polygon[i], next, start, end) <= radius)
            return true;
    }
    return false;
}

}

QRectF stroke_bounds(const Stroke& stroke)
{
    if (stroke.points.empty())
        return {};
    double left = stroke.points.front().x;
    double top = stroke.points.front().y;
    double right = left;
    double bottom = top;
    for (const auto& point : stroke.points) {
        left = std::min(left, double(point.x));
        right = std::max(right, double(point.x));
        top = std::min(top, double(point.y));
        bottom = std::max(bottom, double(point.y));
    }
    const double half = stroke.kind == StrokeKind::Fill ? 0.01 : std::max(stroke.width / 2.0, 0.01);
    return QRectF(QPointF(left, top), QPointF(right, bottom)).adjusted(-half, -half, half, half);
}

double point_segment_distance(QPointF point, QPointF start, QPointF end)
{
    const QPointF direction = end - start;
    const double length_squared = dot(direction, direction);
    if (length_squared <= 0.0)
        return QLineF(point, start).length();
    const double along = std::clamp(dot(point - start, direction) / length_squared, 0.0, 1.0);
    return QLineF(point, start + direction * along).length();
}

double segment_segment_distance(QPointF first_start, QPointF first_end, QPointF second_start, QPointF second_end)
{
    if (segments_intersect(first_start, first_end, second_start, second_end))
        return 0.0;
    return std::min({ point_segment_distance(first_start, second_start, second_end),
        point_segment_distance(first_end, second_start, second_end),
        point_segment_distance(second_start, first_start, first_end),
        point_segment_distance(second_end, first_start, first_end) });
}

bool stroke_hit_by_segment(const Stroke& stroke, QPointF start, QPointF end, double radius)
{
    if (stroke.points.empty())
        return false;
    const double reach = radius + stroke.width / 2.0;
    if (!stroke_bounds(stroke).intersects(segment_bounds(start, end, radius)))
        return false;
    if (stroke.kind == StrokeKind::Fill && stroke.points.size() >= 3)
        return fill_hit_by_segment(stroke, start, end, radius);
    if (stroke.points.size() == 1)
        return point_segment_distance(to_qpoint(stroke.points.front()), start, end) <= reach;
    for (std::size_t i = 1; i < stroke.points.size(); ++i) {
        const double distance
            = segment_segment_distance(to_qpoint(stroke.points[i - 1]), to_qpoint(stroke.points[i]), start, end);
        if (distance <= reach)
            return true;
    }
    return false;
}

std::vector<std::uint64_t> strokes_hit_by_segment(const std::vector<Stroke>& strokes, QPointF start, QPointF end,
    double radius)
{
    std::vector<std::uint64_t> hits;
    for (const auto& stroke : strokes)
        if (stroke_hit_by_segment(stroke, start, end, radius))
            hits.push_back(stroke.id);
    return hits;
}

double fraction_inside(const Stroke& stroke, const QPolygonF& lasso)
{
    if (stroke.points.empty() || lasso.size() < 3)
        return 0.0;
    const auto inside = std::count_if(stroke.points.begin(), stroke.points.end(),
        [&lasso](const InkPoint& point) { return lasso.containsPoint(to_qpoint(point), Qt::OddEvenFill); });
    return double(inside) / double(stroke.points.size());
}

std::vector<std::uint64_t> strokes_in_lasso(const std::vector<Stroke>& strokes, const QPolygonF& lasso,
    double min_fraction)
{
    std::vector<std::uint64_t> selected;
    if (lasso.size() < 3)
        return selected;
    const QRectF lasso_bounds = lasso.boundingRect();
    for (const auto& stroke : strokes) {
        if (!lasso_bounds.intersects(stroke_bounds(stroke)))
            continue;
        if (fraction_inside(stroke, lasso) >= min_fraction)
            selected.push_back(stroke.id);
    }
    return selected;
}

std::vector<std::uint64_t> strokes_in_rect(const std::vector<Stroke>& strokes, const QRectF& rect, double min_fraction)
{
    std::vector<std::uint64_t> selected;
    const QRectF area = rect.normalized();
    if (area.isEmpty())
        return selected;
    for (const auto& stroke : strokes) {
        if (stroke.points.empty() || !area.intersects(stroke_bounds(stroke)))
            continue;
        const auto inside = std::count_if(stroke.points.begin(), stroke.points.end(),
            [&area](const InkPoint& point) { return area.contains(to_qpoint(point)); });
        if (double(inside) / double(stroke.points.size()) >= min_fraction)
            selected.push_back(stroke.id);
    }
    return selected;
}

QRectF selection_bounds(const std::vector<Stroke>& strokes, const std::vector<std::uint64_t>& ids)
{
    QRectF bounds;
    for (const auto& stroke : strokes)
        if (std::find(ids.begin(), ids.end(), stroke.id) != ids.end())
            bounds = bounds.united(stroke_bounds(stroke));
    return bounds;
}
