#pragma once

#include "model.h"
#include <QTransform>
#include <optional>
#include <vector>

struct RecognizedShape {
    ShapeKind kind = ShapeKind::Line;
    std::vector<InkPoint> points;
    ShapeGeometry geometry;
};

std::optional<RecognizedShape> recognize_shape(const std::vector<InkPoint>& points);

bool is_scribble(const std::vector<InkPoint>& points);

std::optional<std::vector<InkPoint>> scribble_fill_region(const std::vector<Stroke>& page_strokes, const std::vector<InkPoint>& scribble);

std::optional<ShapeGeometry> region_shape(const std::vector<Stroke>& page_strokes, const std::vector<InkPoint>& region);

std::vector<InkPoint> shape_points(const ShapeGeometry& geometry, float pressure);

ShapeGeometry snap_shape_to_strokes(ShapeGeometry geometry, const std::vector<Stroke>& page_strokes, float tolerance_pt);

ShapeGeometry move_shape_anchor(ShapeGeometry geometry, int anchor_index, QPointF target);

std::vector<QPointF> shape_handles(const ShapeGeometry& geometry);

Stroke transform_stroke(Stroke stroke, const QTransform& transform);
