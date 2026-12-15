#include "pagetemplate.h"

namespace {

std::vector<QLineF> horizontal_lines(QSizeF size, double start, double spacing)
{
    std::vector<QLineF> lines;
    for (double offset = start; offset < size.height(); offset += spacing)
        lines.emplace_back(0, offset, size.width(), offset);
    return lines;
}

std::vector<QLineF> vertical_lines(QSizeF size, double start, double spacing)
{
    std::vector<QLineF> lines;
    for (double offset = start; offset < size.width(); offset += spacing)
        lines.emplace_back(offset, 0, offset, size.height());
    return lines;
}

std::vector<QLineF> grid_lines(QSizeF size)
{
    std::vector<QLineF> lines = horizontal_lines(size, grid_spacing_pt, grid_spacing_pt);
    const std::vector<QLineF> verticals = vertical_lines(size, grid_spacing_pt, grid_spacing_pt);
    lines.insert(lines.end(), verticals.begin(), verticals.end());
    return lines;
}

}

std::vector<QLineF> template_lines(PageTemplate page_template, QSizeF size_pt)
{
    switch (page_template) {
    case PageTemplate::Lined:
        return horizontal_lines(size_pt, lined_top_margin_pt, lined_spacing_pt);
    case PageTemplate::Grid:
        return grid_lines(size_pt);
    case PageTemplate::Blank:
        break;
    }
    return {};
}
