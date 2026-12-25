#pragma once

#include <QRectF>
#include <QSizeF>

struct PageLayout;

inline constexpr double desktop_max_ppp = 4.0;
inline constexpr double eink_visible_pixels = 24e6;
inline constexpr double eink_neighbour_pixels = 9e6;

int surface_samples(bool eink);
double budgeted_ppp(double wanted_ppp, QSizeF page_pt, double max_pixels);
double eink_raster_ppp(double wanted_ppp, QSizeF page_pt, bool visible, int visible_count);
QPointF pixel_snapped(QPointF point, double pixel_ratio);
PageLayout pixel_snapped(PageLayout layout, double pixel_ratio);
