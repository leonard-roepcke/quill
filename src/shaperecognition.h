#pragma once

#include "model.h"
#include <optional>
#include <vector>

enum class ShapeKind { Line, Rectangle, Ellipse, Triangle };

struct RecognizedShape {
    ShapeKind kind = ShapeKind::Line;
    std::vector<InkPoint> points;
};

std::optional<RecognizedShape> recognize_shape(const std::vector<InkPoint>& points);

bool is_scribble(const std::vector<InkPoint>& points);

std::optional<std::vector<InkPoint>> scribble_fill_region(const std::vector<Stroke>& page_strokes, const std::vector<InkPoint>& scribble);
