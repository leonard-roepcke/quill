#pragma once

#include <QString>
#include <cstdint>
#include <vector>

enum class Tool { Pen, Highlighter, Eraser, Lasso, Laser };
enum class PageTemplate { Blank, Lined, Grid };
enum class StrokeKind { Pen, Highlighter, Fill };

struct InkPoint {
    float x = 0;
    float y = 0;
    float pressure = 1;
};

struct Stroke {
    std::uint64_t id = 0;
    StrokeKind kind = StrokeKind::Pen;
    std::uint32_t argb = 0xff000000;
    float width = 1.5f;
    std::vector<InkPoint> points;
};

struct Page {
    int pdf_index = -1;
    PageTemplate page_template = PageTemplate::Blank;
    float width_pt = 595.0f;
    float height_pt = 842.0f;
    std::vector<Stroke> strokes;
};

struct Document {
    QString pdf_path;
    QString sidecar_path;
    std::vector<Page> pages;
    std::uint64_t next_stroke_id = 1;
};
