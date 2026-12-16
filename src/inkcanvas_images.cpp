#include "inkcanvas.h"

#include "geometry.h"
#include "pageimages.h"
#include <QClipboard>
#include <QDropEvent>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QMimeData>
#include <algorithm>
#include <cmath>

namespace {

constexpr double handle_hit_px = 14.0;
constexpr double tap_slop_px = 4.0;
constexpr double min_image_side_pt = 8.0;
constexpr double stacked_image_offset_pt = 16.0;

bool listed(const std::vector<std::uint64_t>& ids, std::uint64_t id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

std::vector<std::uint64_t> ids_on_page(const Page& page, const std::vector<std::uint64_t>& ids)
{
    std::vector<std::uint64_t> kept;
    for (const Stroke& stroke : page.strokes)
        if (listed(ids, stroke.id))
            kept.push_back(stroke.id);
    for (const PageImage& image : page.images)
        if (listed(ids, image.id))
            kept.push_back(image.id);
    return kept;
}

double lasso_extent(const std::vector<QPointF>& points)
{
    double extent = 0;
    for (const QPointF& point : points)
        extent = std::max(extent, std::hypot(point.x() - points.front().x(), point.y() - points.front().y()));
    return extent;
}

}

bool InkCanvas::pasteImage()
{
    const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
    if (!mime)
        return false;
    return insert_images_inplace(images_from_mime(*mime), paste_point()) > 0;
}

QPointF InkCanvas::paste_point() const
{
    if (m_pointer_point && page_for_point(*m_pointer_point) >= 0)
        return *m_pointer_point;
    const QPointF center(width() / 2.0, height() / 2.0);
    if (page_for_point(center) >= 0 || m_current_page >= static_cast<int>(m_layout.rects.size()))
        return center;
    return m_layout.rects[static_cast<std::size_t>(m_current_page)].center() - m_origin;
}

int InkCanvas::insert_images_inplace(const std::vector<QImage>& images, QPointF item_point)
{
    const int count = m_store ? static_cast<int>(m_store->document().pages.size()) : 0;
    if (images.empty() || count == 0)
        return 0;
    const int hit = page_for_point(item_point);
    const int page = hit >= 0 ? hit : std::clamp(m_current_page, 0, count - 1);
    const Page& model = m_store->document().pages[static_cast<std::size_t>(page)];
    const QSizeF page_size(model.width_pt, model.height_pt);
    const QPointF center = hit >= 0 ? item_to_page(page, item_point) : QPointF(page_size.width() / 2, page_size.height() / 2);
    int added = 0;
    for (const QImage& image : images) {
        const QPointF shift(stacked_image_offset_pt * added, stacked_image_offset_pt * added);
        const std::optional<PageImage> placed = page_image_from(image, center + shift, page_size);
        if (placed && m_store->add_image_inplace(page, *placed) != 0)
            ++added;
    }
    return added;
}

void InkCanvas::hoverMoveEvent(QHoverEvent* event)
{
    m_pointer_point = event->position();
}

void InkCanvas::hoverLeaveEvent(QHoverEvent*)
{
    m_pointer_point.reset();
}

void InkCanvas::dragEnterEvent(QDragEnterEvent* event)
{
    dragMoveEvent(event);
}

void InkCanvas::dragMoveEvent(QDragMoveEvent* event)
{
    if (m_store && mime_has_images(*event->mimeData()))
        event->acceptProposedAction();
    else
        event->ignore();
}

void InkCanvas::dropEvent(QDropEvent* event)
{
    if (insert_images_inplace(images_from_mime(*event->mimeData()), event->position()) > 0)
        event->acceptProposedAction();
    else
        event->ignore();
}

Selection InkCanvas::selection_of(int page, const std::vector<std::uint64_t>& ids) const
{
    Selection selection;
    if (!m_store || page < 0 || page >= static_cast<int>(m_store->document().pages.size()))
        return selection;
    const Page& model = m_store->document().pages[static_cast<std::size_t>(page)];
    std::vector<std::uint64_t> kept = ids_on_page(model, ids);
    if (kept.empty())
        return selection;
    selection.page = page;
    selection.bounds = selection_bounds(model.strokes, kept).united(images_bounds(model.images, kept));
    selection.ids = std::move(kept);
    return selection;
}

std::optional<std::uint64_t> InkCanvas::single_selected_image() const
{
    if (!m_store || m_selection.page < 0 || m_selection.ids.size() != 1)
        return std::nullopt;
    const Page& model = m_store->document().pages[static_cast<std::size_t>(m_selection.page)];
    if (!contains_image_id(model.images, m_selection.ids.front()))
        return std::nullopt;
    return m_selection.ids.front();
}

bool InkCanvas::resize_press_inplace(int page, QPointF page_point)
{
    if (m_selection.page != page || !single_selected_image())
        return false;
    const int corner = corner_near(m_selection.bounds, page_point, handle_hit_px / m_zoom);
    if (corner < 0)
        return false;
    m_selection.dragging = true;
    m_selection.drag_start = page_point;
    m_selection.resize_corner = corner;
    m_selection.resize_rect = m_selection.bounds;
    ++m_overlay_generation;
    update();
    return true;
}

bool InkCanvas::image_tap_inplace(const LassoGesture& lasso)
{
    if (!m_store || lasso.points.empty() || lasso_extent(lasso.points) * m_zoom > tap_slop_px)
        return false;
    const Page& model = m_store->document().pages[static_cast<std::size_t>(lasso.page)];
    const std::optional<std::uint64_t> hit = image_at(model.images, lasso.points.front());
    if (!hit)
        return false;
    set_selection_inplace(selection_of(lasso.page, {*hit}));
    return true;
}

void InkCanvas::resize_extend_inplace(QPointF page_point)
{
    m_selection.resize_rect = resized_keeping_aspect(m_selection.bounds, m_selection.resize_corner, page_point, min_image_side_pt);
    ++m_overlay_generation;
    refresh_selection_rect_inplace();
    update();
}

void InkCanvas::resize_commit_inplace()
{
    const std::optional<std::uint64_t> id = single_selected_image();
    const QRectF rect = m_selection.resize_rect;
    m_selection.dragging = false;
    m_selection.resize_corner = -1;
    m_selection.resize_rect = QRectF();
    ++m_overlay_generation;
    update();
    if (m_store && id)
        m_store->resize_image_inplace(m_selection.page, *id, rect);
    refresh_selection_rect_inplace();
}

QRectF InkCanvas::shown_selection_bounds() const
{
    return m_selection.resize_corner >= 0 ? m_selection.resize_rect : m_selection.bounds;
}
