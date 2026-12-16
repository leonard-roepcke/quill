#pragma once

#include "model.h"
#include <QLineF>
#include <QSizeF>
#include <vector>

inline constexpr double lined_spacing_pt = 24.0;
inline constexpr double lined_top_margin_pt = 72.0;
inline constexpr double grid_spacing_pt = 18.0;
inline constexpr double dot_spacing_pt = 18.0;
inline constexpr double dot_radius_pt = 0.8;
inline constexpr double template_line_width_pt = 0.5;
inline constexpr double template_line_gray = 0.8;

std::vector<QLineF> template_lines(PageTemplate page_template, QSizeF size_pt);
