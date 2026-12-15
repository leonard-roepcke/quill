#include "strokeoutline.h"

#include <QLineF>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace {

constexpr int cap_segments = 8;
constexpr int dot_segments = 16;
constexpr double min_half_width = 0.05;
constexpr double min_point_distance = 1e-3;

struct Sample {
    QPointF position;
    double half_width;
};

double half_width_of(const Stroke& stroke, const InkPoint& point)
{
    const double pressure = stroke.kind == StrokeKind::Pen ? std::clamp(point.pressure, 0.0f, 1.0f) : 1.0;
    return std::max(stroke.width * pressure / 2.0, min_half_width);
}

std::vector<Sample> samples_of(const Stroke& stroke)
{
    std::vector<Sample> samples;
    samples.reserve(stroke.points.size());
    for (const InkPoint& point : stroke.points) {
        const QPointF position(point.x, point.y);
        if (!samples.empty() && QLineF(samples.back().position, position).length() < min_point_distance)
            continue;
        samples.push_back({position, half_width_of(stroke, point)});
    }
    return samples;
}

QPointF unit(QPointF vector)
{
    const double length = std::hypot(vector.x(), vector.y());
    if (length < 1e-9)
        return QPointF(1, 0);
    return vector / length;
}

QPointF normal_at(const std::vector<Sample>& samples, std::size_t index)
{
    const std::size_t before = index == 0 ? 0 : index - 1;
    const std::size_t after = std::min(index + 1, samples.size() - 1);
    const QPointF tangent = unit(samples[after].position - samples[before].position);
    return QPointF(-tangent.y(), tangent.x());
}

std::vector<QPointF> arc(QPointF center, double radius, double start_angle, double sweep, int segments)
{
    std::vector<QPointF> points;
    points.reserve(segments + 1);
    for (int i = 0; i <= segments; ++i) {
        const double angle = start_angle + sweep * i / segments;
        points.emplace_back(center.x() + radius * std::cos(angle), center.y() + radius * std::sin(angle));
    }
    return points;
}

double angle_of(QPointF vector)
{
    return std::atan2(vector.y(), vector.x());
}

std::vector<QPointF> append(std::vector<QPointF> target, const std::vector<QPointF>& tail)
{
    target.insert(target.end(), tail.begin(), tail.end());
    return target;
}

std::vector<QPointF> outline_of(const std::vector<Sample>& samples)
{
    std::vector<QPointF> left;
    std::vector<QPointF> right;
    left.reserve(samples.size());
    right.reserve(samples.size());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const QPointF offset = normal_at(samples, i) * samples[i].half_width;
        left.push_back(samples[i].position + offset);
        right.push_back(samples[i].position - offset);
    }
    const Sample& last = samples.back();
    const Sample& first = samples.front();
    std::vector<QPointF> outline = std::move(left);
    outline = append(std::move(outline), arc(last.position, last.half_width, angle_of(normal_at(samples, samples.size() - 1)), -std::numbers::pi, cap_segments));
    outline.insert(outline.end(), right.rbegin(), right.rend());
    return append(std::move(outline), arc(first.position, first.half_width, angle_of(-normal_at(samples, 0)), -std::numbers::pi, cap_segments));
}

std::vector<QPointF> fill_outline(const Stroke& stroke)
{
    std::vector<QPointF> outline;
    outline.reserve(stroke.points.size());
    for (const InkPoint& point : stroke.points)
        outline.emplace_back(point.x, point.y);
    return outline;
}

}

std::vector<QPointF> stroke_outline(const Stroke& stroke)
{
    if (stroke.kind == StrokeKind::Fill)
        return fill_outline(stroke);
    const std::vector<Sample> samples = samples_of(stroke);
    if (samples.empty())
        return {};
    if (samples.size() == 1)
        return arc(samples.front().position, samples.front().half_width, 0, 2 * std::numbers::pi, dot_segments);
    return outline_of(samples);
}
