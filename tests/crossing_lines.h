#pragma once

#include "model.h"
#include "strokegeometry.h"

#include <QLineF>
#include <QPointF>
#include <QRectF>
#include <cmath>
#include <vector>

namespace crossing {

inline constexpr float line_width = 6.0f;
inline constexpr float line_pressure = 0.7f;

struct Region {
    std::vector<int> cycle;
    QRectF scribble_area;
};

inline std::vector<QLineF> lines()
{
    return { QLineF(30, 200, 560, 180), QLineF(40, 190, 560, 377), QLineF(390, 140, 300, 420), QLineF(520, 130, 430, 460) };
}

inline std::vector<Region> regions()
{
    return { { { 0, 2, 1 }, QRectF(215, 205, 60, 40) }, { { 0, 3, 1, 2 }, QRectF(385, 225, 60, 45) } };
}

inline double half_width()
{
    return stroke_radius(line_width, line_pressure, true);
}

inline std::vector<Stroke> strokes()
{
    std::vector<Stroke> result;
    for (const QLineF& line : lines()) {
        Stroke stroke;
        stroke.id = result.size() + 1;
        stroke.width = line_width;
        const int steps = int(line.length() / 2.0);
        for (int i = 0; i <= steps; ++i) {
            const QPointF point = line.pointAt(double(i) / steps);
            stroke.points.push_back({ float(point.x()), float(point.y()), line_pressure });
        }
        result.push_back(stroke);
    }
    return result;
}

inline QPointF crossing_of(const QLineF& first, const QLineF& second)
{
    QPointF point;
    first.intersects(second, &point);
    return point;
}

inline QPointF centroid(const Region& region)
{
    const std::vector<QLineF> all = lines();
    QPointF sum;
    for (std::size_t i = 0; i < region.cycle.size(); ++i)
        sum += crossing_of(all[std::size_t(region.cycle[i])], all[std::size_t(region.cycle[(i + 1) % region.cycle.size()])]);
    return sum / double(region.cycle.size());
}

inline QLineF shifted(const QLineF& line, QPointF toward, double distance)
{
    const QPointF direction = (line.p2() - line.p1()) / line.length();
    QPointF normal(-direction.y(), direction.x());
    if (QPointF::dotProduct(normal, toward - line.p1()) < 0)
        normal = -normal;
    return line.translated(normal * distance);
}

inline std::vector<QPointF> corners(const Region& region, double inset)
{
    const std::vector<QLineF> all = lines();
    const QPointF center = centroid(region);
    std::vector<QPointF> result;
    for (std::size_t i = 0; i < region.cycle.size(); ++i) {
        const QLineF first = shifted(all[std::size_t(region.cycle[i])], center, inset);
        const QLineF second = shifted(all[std::size_t(region.cycle[(i + 1) % region.cycle.size()])], center, inset);
        result.push_back(crossing_of(first, second));
    }
    return result;
}

inline std::vector<QPointF> corner_samples(const Region& region, double depth)
{
    const std::vector<QPointF> ink = corners(region, half_width());
    const std::vector<QPointF> deeper = corners(region, half_width() + 1.0);
    std::vector<QPointF> result;
    for (std::size_t i = 0; i < ink.size(); ++i) {
        const QPointF direction = deeper[i] - ink[i];
        result.push_back(ink[i] + direction / std::hypot(direction.x(), direction.y()) * depth);
    }
    return result;
}

inline std::vector<QPointF> edge_samples(const Region& region, double inset, int per_edge)
{
    const std::vector<QPointF> ring = corners(region, inset);
    std::vector<QPointF> result;
    for (std::size_t i = 0; i < ring.size(); ++i)
        for (int step = 1; step < per_edge; ++step)
            result.push_back(QLineF(ring[i], ring[(i + 1) % ring.size()]).pointAt(double(step) / per_edge));
    return result;
}

}
