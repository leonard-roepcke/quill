#pragma once

#include "model.h"
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <cstdint>
#include <vector>

QRectF stroke_bounds(const Stroke& stroke);
double point_segment_distance(QPointF point, QPointF start, QPointF end);
double segment_segment_distance(QPointF first_start, QPointF first_end, QPointF second_start, QPointF second_end);
bool stroke_hit_by_segment(const Stroke& stroke, QPointF start, QPointF end, double radius);
std::vector<std::uint64_t> strokes_hit_by_segment(const std::vector<Stroke>& strokes, QPointF start, QPointF end,
    double radius);
double fraction_inside(const Stroke& stroke, const QPolygonF& lasso);
std::vector<std::uint64_t> strokes_in_lasso(const std::vector<Stroke>& strokes, const QPolygonF& lasso,
    double min_fraction = 0.5);
std::vector<std::uint64_t> strokes_in_rect(const std::vector<Stroke>& strokes, const QRectF& rect,
    double min_fraction = 0.5);
QRectF selection_bounds(const std::vector<Stroke>& strokes, const std::vector<std::uint64_t>& ids);
