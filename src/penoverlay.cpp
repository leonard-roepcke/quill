#include "penoverlay.h"

#include <algorithm>

bool region_contains(const OverlayRegion& region, QPointF position_px)
{
    const auto holds = [position_px](const QRect& rect) { return QRectF(rect).contains(position_px); };
    return holds(region.active) && std::none_of(region.excluded.begin(), region.excluded.end(), holds);
}

bool region_is_open(const OverlayRegion& region)
{
    const auto covers = [&region](const QRect& rect) { return rect.contains(region.active); };
    return !region.active.isEmpty() && std::none_of(region.excluded.begin(), region.excluded.end(), covers);
}

QColor overlay_color(const QColor& color, OverlayPen pen)
{
    const int gray = qGray(color.rgb());
    const int shown = pen == OverlayPen::Highlighter ? 255 - (255 - gray) * color.alpha() / 255 : gray;
    return QColor(shown, shown, shown);
}

#ifndef Q_OS_ANDROID
bool is_pen_overlay_device()
{
    return false;
}

std::unique_ptr<PenOverlay> make_pen_overlay()
{
    return nullptr;
}
#endif
