#include "inkcanvas.h"

#include "geometry.h"
#include "pageimages.h"
#include <QClipboard>
#include <QDropEvent>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QMimeData>
#include <algorithm>

namespace {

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

}

bool InkCanvas::pasteImage()
{
    const QMimeData* mime = QGuiApplication::clipboard()->mimeData();
    if (!mime)
        return false;
    return insert_images_inplace(images_from_mime(*mime), paste_point()) > 0;
}

bool InkCanvas::insertImageFile(const QString& path)
{
    const QImage image(path);
    return !image.isNull() && insert_images_inplace({ image }, paste_point()) > 0;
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

void InkCanvas::hoverEnterEvent(QHoverEvent* event)
{
    m_pointer_point = event->position();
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
