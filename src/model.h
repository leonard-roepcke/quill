#pragma once

#include <QByteArray>
#include <QRectF>
#include <QString>
#include <QPointF>
#include <cstdint>
#include <optional>
#include <vector>

enum class Tool { Pen, Highlighter, Eraser, Lasso, Laser };
enum class PageTemplate { Blank, Lined, Grid, Dotted };
enum class StrokeKind { Pen, Highlighter, Fill };
enum class ShapeKind { Line, Rectangle, Ellipse, Triangle };

struct InkPoint {
    float x = 0;
    float y = 0;
    float pressure = 1;
};

struct ShapeGeometry {
    ShapeKind kind = ShapeKind::Line;
    std::vector<QPointF> anchors;
};

struct Stroke {
    std::uint64_t id = 0;
    StrokeKind kind = StrokeKind::Pen;
    std::uint32_t argb = 0xff000000;
    float width = 1.5f;
    std::vector<InkPoint> points;
    std::optional<ShapeGeometry> shape;
};

struct PageImage {
    std::uint64_t id = 0;
    QRectF rect_pt;
    QByteArray png;
};

struct Page {
    int pdf_index = -1;
    PageTemplate page_template = PageTemplate::Blank;
    float width_pt = 595.0f;
    float height_pt = 842.0f;
    std::vector<Stroke> strokes;
    std::vector<PageImage> images;
};

struct Document {
    QString pdf_path;
    QString sidecar_path;
    std::vector<Page> pages;
    std::uint64_t next_stroke_id = 1;
};
