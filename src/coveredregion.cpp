#include "coveredregion.h"

#include <QQuickItem>
#include <algorithm>

namespace {

constexpr QRectF everywhere(-1e6, -1e6, 2e6, 2e6);
constexpr QMargins exclusion_margins(2, 2, 2, 2);

QRect device_rect(const QRectF& scene_rect, double pixel_ratio)
{
    return QRectF(scene_rect.topLeft() * pixel_ratio, scene_rect.size() * pixel_ratio).toAlignedRect();
}

QRectF scene_rect(const QQuickItem* item)
{
    return item->mapRectToScene(QRectF(QPointF(), item->size()));
}

bool covers_canvas(const QQuickItem* item)
{
    return item->flags().testFlag(QQuickItem::ItemHasContents) || item->acceptedMouseButtons() != Qt::NoButton
        || item->acceptTouchEvents();
}

std::vector<QQuickItem*> paint_order(const QQuickItem* parent)
{
    const QList<QQuickItem*> items = parent->childItems();
    std::vector<QQuickItem*> children(items.begin(), items.end());
    std::stable_sort(children.begin(), children.end(),
        [](const QQuickItem* left, const QQuickItem* right) { return left->z() < right->z(); });
    return children;
}

std::vector<QRectF> with_cover(std::vector<QRectF> covers, const QQuickItem* item)
{
    if (!item->isVisible() || item->opacity() <= 0)
        return covers;
    if (item->inherits("QQuickOverlay")) {
        covers.push_back(everywhere);
        return covers;
    }
    if (covers_canvas(item) && !item->size().isEmpty()) {
        covers.push_back(scene_rect(item));
        return covers;
    }
    for (const QQuickItem* child : item->childItems())
        covers = with_cover(std::move(covers), child);
    return covers;
}

std::vector<QRectF> with_later_siblings(std::vector<QRectF> covers, const QQuickItem* item)
{
    const std::vector<QQuickItem*> siblings = paint_order(item->parentItem());
    const auto self = std::find(siblings.begin(), siblings.end(), item);
    if (self == siblings.end())
        return covers;
    for (auto sibling = std::next(self); sibling != siblings.end(); ++sibling)
        covers = with_cover(std::move(covers), *sibling);
    return covers;
}

std::vector<QRectF> covers_above(const QQuickItem* root, const QQuickItem* canvas)
{
    std::vector<QRectF> covers;
    for (const QQuickItem* child : canvas->childItems())
        covers = with_cover(std::move(covers), child);
    for (const QQuickItem* item = canvas; item != root && item->parentItem(); item = item->parentItem())
        covers = with_later_siblings(std::move(covers), item);
    return covers;
}

QRectF visible_scene_rect(const QQuickItem* canvas)
{
    QRectF shown = scene_rect(canvas);
    for (const QQuickItem* item = canvas->parentItem(); item; item = item->parentItem())
        if (item->clip())
            shown = shown.intersected(scene_rect(item));
    return shown;
}

}

OverlayRegion canvas_region(const QQuickItem* root, const QQuickItem* canvas, double pixel_ratio)
{
    OverlayRegion region;
    region.active = device_rect(visible_scene_rect(canvas), pixel_ratio);
    for (const QRectF& cover : covers_above(root, canvas)) {
        const QRect covered = device_rect(cover, pixel_ratio);
        if (covered.intersects(region.active))
            region.excluded.push_back(covered.marginsAdded(exclusion_margins).intersected(region.active));
    }
    return region;
}
