#pragma once

#include "model.h"
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <cstdint>
#include <vector>

struct InkVertex {
    float x = 0;
    float y = 0;
};

struct TessStyle {
    float width = 1.5f;
    bool pressure_sensitive = true;
    float tolerance = 0.04f;
};

struct TessTail {
    int count = 0;
    InkPoint last;
    float radius = 0;
    float dir_x = 0;
    float dir_y = 0;
};

struct TessStep {
    TessTail tail;
    std::vector<InkVertex> vertices;
};

float stroke_radius(float width, float pressure, bool pressure_sensitive);
float pen_pressure(float raw);
float smooth_pressure(float previous, float raw);
TessStyle style_of(const Stroke& stroke);
TessStep tessellate_append(TessTail tail, const InkPoint& point, const TessStyle& style);
std::vector<InkVertex> tessellate_cap(const TessTail& tail, const TessStyle& style);
std::vector<InkVertex> tessellate_points(const std::vector<InkPoint>& points, const TessStyle& style);
std::vector<InkVertex> tessellate_stroke(const Stroke& stroke);
std::vector<InkVertex> triangulate_polygon(const std::vector<InkPoint>& outline);
double polygon_area(const std::vector<InkPoint>& outline);
double triangles_area(const std::vector<InkVertex>& triangles);

struct PageLayout {
    std::vector<QRectF> rects;
    QSizeF content_size;
};

inline constexpr double page_gap = 16.0;

PageLayout layout_pages(const std::vector<QSizeF>& sizes_pt, double zoom, double viewport_width);
double fit_width_zoom(const std::vector<QSizeF>& sizes_pt, double viewport_width);
int page_at(const PageLayout& layout, QPointF content_point);
int page_nearest(const PageLayout& layout, double content_y);
QPointF content_to_page(const PageLayout& layout, int page, double zoom, QPointF content_point);
QPointF page_to_content(const PageLayout& layout, int page, double zoom, QPointF page_point);

struct StrokeChunk {
    std::uint64_t key = 0;
    std::vector<int> indices;
};

inline constexpr std::uint64_t chunk_period = 32;
inline constexpr std::size_t chunk_max = 96;

std::vector<StrokeChunk> chunk_strokes(const std::vector<Stroke>& strokes, const std::vector<std::uint64_t>& hidden);
std::vector<InkVertex> dashed_lines(const std::vector<QPointF>& polyline, double dash, bool closed);
