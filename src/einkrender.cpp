#include "einkrender.h"

#include "strokegeometry.h"
#include <algorithm>
#include <cmath>

namespace {

constexpr int desktop_samples = 4;
constexpr int eink_samples = 2;

}

int surface_samples(bool eink)
{
    return eink ? eink_samples : desktop_samples;
}

double budgeted_ppp(double wanted_ppp, QSizeF page_pt, double max_pixels)
{
    const double area = page_pt.width() * page_pt.height();
    if (area <= 0)
        return wanted_ppp;
    return std::min(wanted_ppp, std::sqrt(max_pixels / area));
}

double eink_raster_ppp(double wanted_ppp, QSizeF page_pt, bool visible, int visible_count)
{
    const double budget = visible ? eink_visible_pixels / std::max(visible_count, 1) : eink_neighbour_pixels;
    return budgeted_ppp(wanted_ppp, page_pt, budget);
}

QPointF pixel_snapped(QPointF point, double pixel_ratio)
{
    return QPointF(std::round(point.x() * pixel_ratio), std::round(point.y() * pixel_ratio)) / pixel_ratio;
}

PageLayout pixel_snapped(PageLayout layout, double pixel_ratio)
{
    for (QRectF& rect : layout.rects)
        rect.moveTopLeft(pixel_snapped(rect.topLeft(), pixel_ratio));
    return layout;
}
