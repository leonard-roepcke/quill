#include "documentstore.h"

#include "imagecommands.h"
#include "pageimages.h"
#include "shaperecognition.h"
#include "storage.h"
#include <algorithm>

namespace {

bool contains_id(const std::vector<std::uint64_t>& ids, std::uint64_t id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

std::vector<std::uint64_t> ids_of(const std::vector<std::pair<std::size_t, Stroke>>& strokes)
{
    std::vector<std::uint64_t> ids;
    ids.reserve(strokes.size());
    for (const auto& entry : strokes)
        ids.push_back(entry.second.id);
    return ids;
}

std::vector<Stroke> insert_strokes(std::vector<Stroke> strokes, const std::vector<std::pair<std::size_t, Stroke>>& entries)
{
    for (const auto& [index, stroke] : entries) {
        const auto position = std::min(index, strokes.size());
        strokes.insert(strokes.begin() + static_cast<std::ptrdiff_t>(position), stroke);
    }
    return strokes;
}

std::vector<Stroke> erase_strokes(std::vector<Stroke> strokes, const std::vector<std::uint64_t>& ids)
{
    std::erase_if(strokes, [&ids](const Stroke& stroke) { return contains_id(ids, stroke.id); });
    return strokes;
}

std::vector<Stroke> shift_strokes(std::vector<Stroke> strokes, const std::vector<std::uint64_t>& ids, QPointF delta_pt)
{
    const auto delta_x = static_cast<float>(delta_pt.x());
    const auto delta_y = static_cast<float>(delta_pt.y());
    for (auto& stroke : strokes) {
        if (!contains_id(ids, stroke.id))
            continue;
        for (auto& point : stroke.points) {
            point.x += delta_x;
            point.y += delta_y;
        }
        if (!stroke.shape)
            continue;
        for (auto& anchor : stroke.shape->anchors)
            anchor += delta_pt;
    }
    return strokes;
}

std::vector<Stroke> replaced_strokes(std::vector<Stroke> strokes, const std::vector<Stroke>& replacements)
{
    for (auto& stroke : strokes) {
        const auto match = std::ranges::find(replacements, stroke.id, &Stroke::id);
        if (match != replacements.end())
            stroke = *match;
    }
    return strokes;
}

std::vector<Stroke> new_strokes_of(const std::vector<std::pair<std::size_t, Stroke>>& entries)
{
    std::vector<Stroke> strokes;
    strokes.reserve(entries.size());
    for (const auto& entry : entries)
        strokes.push_back(entry.second);
    return strokes;
}

std::vector<std::pair<std::size_t, Stroke>> indexed_strokes(const std::vector<Stroke>& strokes,
    const std::vector<std::uint64_t>& ids)
{
    std::vector<std::pair<std::size_t, Stroke>> entries;
    for (std::size_t i = 0; i < strokes.size(); ++i)
        if (contains_id(ids, strokes[i].id))
            entries.emplace_back(i, strokes[i]);
    return entries;
}

std::vector<Stroke> shifted_copies(const std::vector<Stroke>& strokes, const std::vector<std::uint64_t>& ids, QPointF offset_pt)
{
    std::vector<Stroke> copies;
    for (const auto& stroke : strokes)
        if (contains_id(ids, stroke.id))
            copies.push_back(stroke);
    std::vector<std::uint64_t> copy_ids;
    for (const auto& copy : copies)
        copy_ids.push_back(copy.id);
    return shift_strokes(std::move(copies), copy_ids, offset_pt);
}

bool has_page(const Document& document, int page)
{
    return page >= 0 && page < static_cast<int>(document.pages.size());
}

template <typename Transform>
Document transform_page_strokes(Document document, int page, Transform transform)
{
    if (!has_page(document, page))
        return document;
    auto& strokes = document.pages[static_cast<std::size_t>(page)].strokes;
    strokes = transform(std::move(strokes));
    return document;
}

std::vector<Stroke> forward_strokes(std::vector<Stroke> strokes, const Command& command)
{
    using Kind = Command::Kind;
    switch (command.kind) {
    case Kind::AddStrokes:
        return insert_strokes(std::move(strokes), command.strokes);
    case Kind::RemoveStrokes:
        return erase_strokes(std::move(strokes), ids_of(command.strokes));
    case Kind::MoveStrokes:
        return shift_strokes(std::move(strokes), command.ids, command.delta_pt);
    case Kind::ReplaceStrokes:
        return replaced_strokes(std::move(strokes), new_strokes_of(command.strokes));
    case Kind::InsertPage:
    case Kind::ResizeImages:
    case Kind::DeletePage:
        break;
    }
    return strokes;
}

std::vector<Stroke> backward_strokes(std::vector<Stroke> strokes, const Command& command)
{
    using Kind = Command::Kind;
    switch (command.kind) {
    case Kind::AddStrokes:
        return erase_strokes(std::move(strokes), ids_of(command.strokes));
    case Kind::RemoveStrokes:
        return insert_strokes(std::move(strokes), command.strokes);
    case Kind::MoveStrokes:
        return shift_strokes(std::move(strokes), command.ids, -command.delta_pt);
    case Kind::ReplaceStrokes:
        return replaced_strokes(std::move(strokes), command.previous);
    case Kind::InsertPage:
    case Kind::ResizeImages:
    case Kind::DeletePage:
        break;
    }
    return strokes;
}

Document insert_page(Document document, int index, const Page& page)
{
    const auto position = std::clamp(index, 0, static_cast<int>(document.pages.size()));
    document.pages.insert(document.pages.begin() + position, page);
    return document;
}

Document erase_page(Document document, int index)
{
    if (has_page(document, index))
        document.pages.erase(document.pages.begin() + index);
    return document;
}

bool is_page_command(const Command& command)
{
    return command.kind == Command::Kind::InsertPage || command.kind == Command::Kind::DeletePage;
}

Document apply_page_command(Document document, const Command& command, bool forward)
{
    const bool inserting = (command.kind == Command::Kind::InsertPage) == forward;
    if (inserting)
        return insert_page(std::move(document), command.page, command.inserted_page);
    return erase_page(std::move(document), command.page);
}

}

Page inserted_page_after(const Document& document, int after_page, PageTemplate page_template)
{
    Page page = blank_page(page_template);
    if (document.pages.empty())
        return page;
    const int reference = std::clamp(after_page, 0, static_cast<int>(document.pages.size()) - 1);
    page.width_pt = document.pages[static_cast<std::size_t>(reference)].width_pt;
    page.height_pt = document.pages[static_cast<std::size_t>(reference)].height_pt;
    return page;
}

bool page_deletable(const Document& document, int page)
{
    if (!has_page(document, page) || document.pages.size() < 2)
        return false;
    return document.pages[static_cast<std::size_t>(page)].pdf_index < 0;
}

Document apply_command(Document document, const Command& command)
{
    if (is_page_command(command))
        return apply_page_command(std::move(document), command, true);
    return transform_page_strokes(images_applied(std::move(document), command), command.page,
        [&command](std::vector<Stroke> strokes) { return forward_strokes(std::move(strokes), command); });
}

Document revert_command(Document document, const Command& command)
{
    if (is_page_command(command))
        return apply_page_command(std::move(document), command, false);
    return transform_page_strokes(images_reverted(std::move(document), command), command.page,
        [&command](std::vector<Stroke> strokes) { return backward_strokes(std::move(strokes), command); });
}

DocumentStore::DocumentStore(QObject* parent)
    : QObject(parent)
    , m_save(save_document)
    , m_edit_probe([] { return false; })
{
    m_autosave.setSingleShot(true);
    m_autosave.setInterval(800);
    connect(&m_autosave, &QTimer::timeout, this, &DocumentStore::flush);
    connect(this, &DocumentStore::changed, this, [this] {
        m_dirty = true;
        m_autosave.start();
    });
}

DocumentStore::~DocumentStore()
{
    flush();
}

const Document& DocumentStore::document() const
{
    return m_document;
}

int DocumentStore::page_count() const
{
    return static_cast<int>(m_document.pages.size());
}

bool DocumentStore::can_undo() const
{
    return !m_undo.empty();
}

bool DocumentStore::can_redo() const
{
    return !m_redo.empty();
}

bool DocumentStore::dirty() const
{
    return m_dirty;
}

bool DocumentStore::valid_page(int page) const
{
    return has_page(m_document, page);
}

void DocumentStore::set_autosave_delay_inplace(int milliseconds)
{
    m_autosave.setInterval(milliseconds);
}

bool DocumentStore::being_edited() const
{
    return m_edit_probe();
}

void DocumentStore::set_save_function_inplace(SaveFunction save)
{
    m_save = std::move(save);
}

void DocumentStore::set_edit_probe_inplace(std::function<bool()> probe)
{
    m_edit_probe = std::move(probe);
}

void DocumentStore::reset_inplace(Document document)
{
    flush();
    m_document = std::move(document);
    m_undo.clear();
    m_redo.clear();
    m_dirty = false;
    emit documentReset();
    emit pageCountChanged();
    emit historyChanged();
}

void DocumentStore::announce(const Command& command)
{
    if (is_page_command(command)) {
        emit pagesChanged();
        emit pageCountChanged();
    } else {
        emit pageChanged(command.page);
    }
    emit historyChanged();
    emit changed();
}

void DocumentStore::record_inplace(Command command)
{
    m_document = apply_command(std::move(m_document), command);
    m_undo.push_back(std::move(command));
    m_redo.clear();
    announce(m_undo.back());
}

std::uint64_t DocumentStore::add_stroke_inplace(int page, Stroke stroke)
{
    if (!valid_page(page) || stroke.points.empty())
        return 0;
    stroke.id = m_document.next_stroke_id++;
    const auto id = stroke.id;
    Command command;
    command.kind = Command::Kind::AddStrokes;
    command.page = page;
    command.strokes.emplace_back(m_document.pages[static_cast<std::size_t>(page)].strokes.size(), std::move(stroke));
    record_inplace(std::move(command));
    return id;
}

std::vector<std::uint64_t> DocumentStore::add_strokes_inplace(int page, std::vector<Stroke> strokes)
{
    return add_items_inplace(page, std::move(strokes), {});
}

std::vector<std::uint64_t> DocumentStore::add_items_inplace(int page, std::vector<Stroke> strokes, std::vector<PageImage> images)
{
    std::erase_if(strokes, [](const Stroke& stroke) { return stroke.points.empty(); });
    std::erase_if(images, [](const PageImage& image) { return image.png.isEmpty() || image.rect_pt.isEmpty(); });
    if (!valid_page(page) || (strokes.empty() && images.empty()))
        return {};
    const Page& target = m_document.pages[static_cast<std::size_t>(page)];
    Command command;
    command.kind = Command::Kind::AddStrokes;
    command.page = page;
    std::vector<std::uint64_t> ids;
    for (auto& stroke : strokes) {
        stroke.id = m_document.next_stroke_id++;
        ids.push_back(stroke.id);
        command.strokes.emplace_back(target.strokes.size() + command.strokes.size(), std::move(stroke));
    }
    for (auto& image : images) {
        image.id = m_document.next_stroke_id++;
        ids.push_back(image.id);
        command.images.emplace_back(target.images.size() + command.images.size(), std::move(image));
    }
    record_inplace(std::move(command));
    return ids;
}

std::uint64_t DocumentStore::add_image_inplace(int page, PageImage image)
{
    const std::vector<std::uint64_t> ids = add_items_inplace(page, {}, {std::move(image)});
    return ids.empty() ? 0 : ids.front();
}

void DocumentStore::resize_image_inplace(int page, std::uint64_t id, QRectF rect_pt)
{
    if (!valid_page(page) || rect_pt.isEmpty())
        return;
    const auto entries = indexed_images(m_document.pages[static_cast<std::size_t>(page)].images, {id});
    if (entries.empty() || entries.front().second.rect_pt == rect_pt)
        return;
    Command command;
    command.kind = Command::Kind::ResizeImages;
    command.page = page;
    command.image_rects.push_back({id, entries.front().second.rect_pt, rect_pt});
    record_inplace(std::move(command));
}

std::vector<std::uint64_t> DocumentStore::duplicate_strokes_inplace(int page, const std::vector<std::uint64_t>& ids,
    QPointF offset_pt)
{
    if (!valid_page(page))
        return {};
    const Page& source = m_document.pages[static_cast<std::size_t>(page)];
    std::vector<PageImage> image_copies = images_with(source.images, ids);
    image_copies = shift_images(std::move(image_copies), image_ids(image_copies), offset_pt);
    return add_items_inplace(page, shifted_copies(source.strokes, ids, offset_pt), std::move(image_copies));
}

void DocumentStore::remove_strokes_inplace(int page, const std::vector<std::uint64_t>& ids)
{
    if (!valid_page(page))
        return;
    auto entries = indexed_strokes(m_document.pages[static_cast<std::size_t>(page)].strokes, ids);
    auto image_entries = indexed_images(m_document.pages[static_cast<std::size_t>(page)].images, ids);
    if (entries.empty() && image_entries.empty())
        return;
    Command command;
    command.kind = Command::Kind::RemoveStrokes;
    command.page = page;
    command.strokes = std::move(entries);
    command.images = std::move(image_entries);
    record_inplace(std::move(command));
}

void DocumentStore::replace_strokes_inplace(int page, std::vector<Stroke> strokes)
{
    replace_items_inplace(page, std::move(strokes), {});
}

void DocumentStore::replace_items_inplace(int page, std::vector<Stroke> strokes, std::vector<ImageRectChange> image_rects)
{
    if (!valid_page(page))
        return;
    const auto& current = m_document.pages[static_cast<std::size_t>(page)].strokes;
    Command command;
    command.kind = Command::Kind::ReplaceStrokes;
    command.page = page;
    for (auto& stroke : strokes) {
        const auto match = std::ranges::find(current, stroke.id, &Stroke::id);
        if (match == current.end() || stroke.points.empty())
            continue;
        command.previous.push_back(*match);
        command.strokes.emplace_back(static_cast<std::size_t>(match - current.begin()), std::move(stroke));
    }
    std::erase_if(image_rects, [](const ImageRectChange& change) { return change.after.isEmpty() || change.after == change.before; });
    command.image_rects = std::move(image_rects);
    if (command.strokes.empty() && command.image_rects.empty())
        return;
    record_inplace(std::move(command));
}

void DocumentStore::transform_strokes_inplace(int page, const std::vector<std::uint64_t>& ids, const QTransform& transform)
{
    if (!valid_page(page) || transform.isIdentity())
        return;
    const Page& source = m_document.pages[static_cast<std::size_t>(page)];
    std::vector<Stroke> transformed;
    for (const auto& stroke : source.strokes)
        if (contains_id(ids, stroke.id))
            transformed.push_back(transform_stroke(stroke, transform));
    std::vector<ImageRectChange> image_rects;
    for (const PageImage& image : images_with(source.images, ids))
        image_rects.push_back({image.id, image.rect_pt, transform.mapRect(image.rect_pt).normalized()});
    replace_items_inplace(page, std::move(transformed), std::move(image_rects));
}

void DocumentStore::move_strokes_inplace(int page, const std::vector<std::uint64_t>& ids, QPointF delta_pt)
{
    if (!valid_page(page) || delta_pt.isNull())
        return;
    const auto entries = indexed_strokes(m_document.pages[static_cast<std::size_t>(page)].strokes, ids);
    const auto image_entries = indexed_images(m_document.pages[static_cast<std::size_t>(page)].images, ids);
    if (entries.empty() && image_entries.empty())
        return;
    Command command;
    command.kind = Command::Kind::MoveStrokes;
    command.page = page;
    command.ids = ids_of(entries);
    for (const auto& entry : image_entries)
        command.ids.push_back(entry.second.id);
    command.delta_pt = delta_pt;
    record_inplace(std::move(command));
}

void DocumentStore::insertBlankPage(int after_page, int page_template)
{
    const auto clamped_template = std::clamp(page_template, 0, static_cast<int>(PageTemplate::Dotted));
    Command command;
    command.kind = Command::Kind::InsertPage;
    command.page = std::clamp(after_page + 1, 0, page_count());
    command.inserted_page = inserted_page_after(m_document, after_page, static_cast<PageTemplate>(clamped_template));
    record_inplace(std::move(command));
}

bool DocumentStore::canDeletePage(int page) const
{
    return page_deletable(m_document, page);
}

void DocumentStore::deletePage(int page)
{
    if (!canDeletePage(page))
        return;
    Command command;
    command.kind = Command::Kind::DeletePage;
    command.page = page;
    command.inserted_page = m_document.pages[static_cast<std::size_t>(page)];
    record_inplace(std::move(command));
}

void DocumentStore::undo()
{
    if (m_undo.empty())
        return;
    Command command = std::move(m_undo.back());
    m_undo.pop_back();
    m_document = revert_command(std::move(m_document), command);
    m_redo.push_back(std::move(command));
    announce(m_redo.back());
}

void DocumentStore::redo()
{
    if (m_redo.empty())
        return;
    Command command = std::move(m_redo.back());
    m_redo.pop_back();
    m_document = apply_command(std::move(m_document), command);
    m_undo.push_back(std::move(command));
    announce(m_undo.back());
}

bool DocumentStore::flush()
{
    m_autosave.stop();
    if (!m_dirty)
        return true;
    const auto error = m_save(m_document);
    if (error) {
        emit saveFailed(*error);
        return false;
    }
    m_dirty = false;
    emit saved();
    return true;
}

int DocumentStore::pageTemplateAt(int page) const
{
    if (!valid_page(page))
        return static_cast<int>(PageTemplate::Blank);
    return static_cast<int>(m_document.pages[static_cast<std::size_t>(page)].page_template);
}
