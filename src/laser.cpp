#include "laser.h"

#include <QSGVertexColorMaterial>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <numbers>

namespace {

constexpr double glow_half_width = 10.0;
constexpr double core_half_width = 2.2;
constexpr double min_step = 1.5;
constexpr int disc_slices = 16;
constexpr qint64 frame_ms = 16;

struct Tint {
    float red = 0;
    float green = 0;
    float blue = 0;
    float alpha = 0;
};

constexpr Tint glow_center {255, 40, 40, 150};
constexpr Tint core_center {255, 236, 236, 255};
constexpr Tint core_edge {255, 50, 50, 230};
constexpr Tint clear {0, 0, 0, 0};

LaserVertex vertex(QPointF point, Tint tint)
{
    const float scale = tint.alpha / 255.0f;
    LaserVertex result;
    result.set(static_cast<float>(point.x()), static_cast<float>(point.y()),
        static_cast<unsigned char>(std::lround(tint.red * scale)), static_cast<unsigned char>(std::lround(tint.green * scale)),
        static_cast<unsigned char>(std::lround(tint.blue * scale)), static_cast<unsigned char>(std::lround(tint.alpha)));
    return result;
}

double length_of(QPointF vector)
{
    return std::hypot(vector.x(), vector.y());
}

QPointF normal_of(QPointF direction)
{
    return {-direction.y(), direction.x()};
}

QPointF unit(QPointF vector, QPointF fallback)
{
    const double length = length_of(vector);
    return length > 1e-9 ? vector / length : fallback;
}

std::vector<LaserVertex> appended_quad(std::vector<LaserVertex> target, const std::vector<LaserVertex>& corners)
{
    target.insert(target.end(), {corners[0], corners[1], corners[2], corners[1], corners[3], corners[2]});
    return target;
}

std::vector<LaserVertex> appended_band(std::vector<LaserVertex> target, QPointF from, QPointF from_normal, QPointF to,
    QPointF to_normal, double half_width, Tint center, Tint edge)
{
    const QPointF from_offset = from_normal * half_width;
    const QPointF to_offset = to_normal * half_width;
    target = appended_quad(std::move(target),
        {vertex(from + from_offset, edge), vertex(from, center), vertex(to + to_offset, edge), vertex(to, center)});
    return appended_quad(std::move(target),
        {vertex(from, center), vertex(from - from_offset, edge), vertex(to, center), vertex(to - to_offset, edge)});
}

std::vector<LaserVertex> segment_block(QPointF from, QPointF from_normal, QPointF to, QPointF to_normal)
{
    std::vector<LaserVertex> block;
    block = appended_band(std::move(block), from, from_normal, to, to_normal, glow_half_width, glow_center, clear);
    return appended_band(std::move(block), from, from_normal, to, to_normal, core_half_width, core_center, core_edge);
}

std::vector<LaserVertex> appended_disc(std::vector<LaserVertex> target, QPointF center, double radius, Tint middle, Tint rim)
{
    for (int i = 0; i < disc_slices; ++i) {
        const double first = 2.0 * std::numbers::pi * i / disc_slices;
        const double second = 2.0 * std::numbers::pi * (i + 1) / disc_slices;
        target.push_back(vertex(center, middle));
        target.push_back(vertex(center + QPointF(std::cos(first), std::sin(first)) * radius, rim));
        target.push_back(vertex(center + QPointF(std::cos(second), std::sin(second)) * radius, rim));
    }
    return target;
}

std::vector<LaserVertex> head_disc(QPointF center)
{
    std::vector<LaserVertex> head = appended_disc({}, center, glow_half_width, glow_center, clear);
    return appended_disc(std::move(head), center, core_half_width, core_center, core_edge);
}

int block_size()
{
    static const int size = static_cast<int>(segment_block({}, {}, {}, {}).size());
    return size;
}

std::vector<LaserVertex> with_block(std::vector<LaserVertex> body, std::size_t offset, const std::vector<LaserVertex>& block)
{
    std::copy(block.begin(), block.end(), body.begin() + static_cast<std::ptrdiff_t>(offset));
    return body;
}

LaserVertex faded(LaserVertex vertex, float alpha)
{
    const auto scale = [alpha](unsigned char channel) { return static_cast<unsigned char>(std::lround(channel * alpha)); };
    vertex.r = scale(vertex.r);
    vertex.g = scale(vertex.g);
    vertex.b = scale(vertex.b);
    vertex.a = scale(vertex.a);
    return vertex;
}

std::unique_ptr<QSGGeometry> laser_geometry(int capacity)
{
    auto geometry = std::make_unique<QSGGeometry>(QSGGeometry::defaultAttributes_ColoredPoint2D(), capacity);
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    geometry->setVertexDataPattern(QSGGeometry::StreamPattern);
    std::memset(geometry->vertexData(), 0, static_cast<std::size_t>(capacity) * sizeof(LaserVertex));
    return geometry;
}

}

LaserTrail laser_pressed(LaserTrail trail, QPointF point, double zoom, qint64 now_ms)
{
    const bool continuing = laser_alpha(trail, now_ms) > 0 && trail.zoom == zoom;
    if (!continuing) {
        const std::uint64_t generation = trail.generation + 1;
        const std::uint64_t revision = trail.revision + 1;
        trail = {};
        trail.generation = generation;
        trail.revision = revision;
        trail.zoom = zoom;
    }
    trail.final_count = static_cast<int>(trail.body.size());
    trail.previous_point = point;
    trail.last_point = point;
    trail.has_direction = false;
    trail.drawing = true;
    trail.shown = true;
    trail.head = head_disc(point);
    ++trail.revision;
    return trail;
}

LaserTrail laser_moved(LaserTrail trail, QPointF point)
{
    if (!trail.drawing || length_of(point - trail.last_point) < min_step)
        return trail;
    const QPointF direction = unit(point - trail.last_point, QPointF(1, 0));
    QPointF start_normal = normal_of(direction);
    if (trail.has_direction) {
        start_normal = normal_of(unit(trail.last_direction + direction, direction));
        const std::size_t offset = trail.body.size() - static_cast<std::size_t>(block_size());
        trail.body = with_block(std::move(trail.body), offset,
            segment_block(trail.previous_point, trail.last_start_normal, trail.last_point, start_normal));
    }
    trail.final_count = static_cast<int>(trail.body.size());
    const std::vector<LaserVertex> block = segment_block(trail.last_point, start_normal, point, normal_of(direction));
    trail.body.insert(trail.body.end(), block.begin(), block.end());
    trail.previous_point = trail.last_point;
    trail.last_point = point;
    trail.last_direction = direction;
    trail.last_start_normal = start_normal;
    trail.has_direction = true;
    trail.head = head_disc(point);
    ++trail.revision;
    return trail;
}

LaserTrail laser_lifted(LaserTrail trail, qint64 now_ms)
{
    if (!trail.drawing)
        return trail;
    trail.drawing = false;
    trail.lifted_ms = now_ms;
    ++trail.revision;
    return trail;
}

float laser_alpha(const LaserTrail& trail, qint64 now_ms)
{
    if (!trail.shown)
        return 0;
    if (trail.drawing)
        return 1;
    const qint64 fading = now_ms - trail.lifted_ms - laser_hold_ms;
    if (fading <= 0)
        return 1;
    if (fading >= laser_fade_ms)
        return 0;
    const double remaining = 1.0 - static_cast<double>(fading) / laser_fade_ms;
    return static_cast<float>(remaining * remaining);
}

qint64 laser_next_tick_ms(const LaserTrail& trail, qint64 now_ms)
{
    if (!trail.shown || trail.drawing)
        return -1;
    const qint64 since_lift = now_ms - trail.lifted_ms;
    if (since_lift < laser_hold_ms)
        return laser_hold_ms - since_lift;
    if (since_lift < laser_hold_ms + laser_fade_ms)
        return std::min(frame_ms, laser_hold_ms + laser_fade_ms - since_lift);
    return -1;
}

LaserNode::LaserNode()
{
    setGeometry(laser_geometry(laser_min_capacity).release());
    setMaterial(new QSGVertexColorMaterial);
    setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
}

void sync_laser_node_inplace(LaserNode& node, const LaserTrail& trail, float alpha)
{
    if (node.generation == trail.generation && node.revision == trail.revision && node.alpha == alpha)
        return;
    const int head = static_cast<int>(trail.head.size());
    const int needed = head + static_cast<int>(trail.body.size());
    bool full = node.generation != trail.generation || node.alpha != alpha;
    if (node.geometry()->vertexCount() < needed) {
        node.setGeometry(laser_geometry(std::max(laser_min_capacity, needed * 2)).release());
        node.written = 0;
        full = true;
    }
    auto* data = static_cast<LaserVertex*>(node.geometry()->vertexData());
    const int from = full ? 0 : std::min(node.final_uploaded, trail.final_count);
    for (int i = 0; i < head; ++i)
        data[i] = faded(trail.head[static_cast<std::size_t>(i)], alpha);
    for (int i = from; i < static_cast<int>(trail.body.size()); ++i)
        data[head + i] = faded(trail.body[static_cast<std::size_t>(i)], alpha);
    if (node.written > needed)
        std::memset(data + needed, 0, static_cast<std::size_t>(node.written - needed) * sizeof(LaserVertex));
    node.written = needed;
    node.final_uploaded = trail.final_count;
    node.generation = trail.generation;
    node.revision = trail.revision;
    node.alpha = alpha;
    node.geometry()->markVertexDataDirty();
    node.markDirty(QSGNode::DirtyGeometry);
}
