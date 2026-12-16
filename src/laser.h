#pragma once

#include <QPointF>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QtGlobal>
#include <cstdint>
#include <vector>

using LaserVertex = QSGGeometry::ColoredPoint2D;

inline constexpr qint64 laser_hold_ms = 500;
inline constexpr qint64 laser_fade_ms = 500;
inline constexpr int laser_min_capacity = 4096;

struct LaserTrail {
    std::uint64_t generation = 0;
    std::uint64_t revision = 0;
    std::vector<LaserVertex> head;
    std::vector<LaserVertex> body;
    int final_count = 0;
    QPointF previous_point;
    QPointF last_point;
    QPointF last_direction;
    QPointF last_start_normal;
    bool has_direction = false;
    bool drawing = false;
    bool shown = false;
    qint64 lifted_ms = 0;
    double zoom = 1;
};

LaserTrail laser_pressed(LaserTrail trail, QPointF point, double zoom, qint64 now_ms);
LaserTrail laser_moved(LaserTrail trail, QPointF point);
LaserTrail laser_lifted(LaserTrail trail, qint64 now_ms);
float laser_alpha(const LaserTrail& trail, qint64 now_ms);
qint64 laser_next_tick_ms(const LaserTrail& trail, qint64 now_ms);

class LaserNode : public QSGGeometryNode {
public:
    LaserNode();
    std::uint64_t generation = 0;
    std::uint64_t revision = 0;
    float alpha = -1;
    int final_uploaded = 0;
    int written = 0;
};

void sync_laser_node_inplace(LaserNode& node, const LaserTrail& trail, float alpha);
