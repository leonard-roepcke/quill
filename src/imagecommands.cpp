#include "imagecommands.h"

#include "pageimages.h"
#include <algorithm>

namespace {

std::vector<std::uint64_t> entry_ids(const std::vector<std::pair<std::size_t, PageImage>>& entries)
{
    std::vector<std::uint64_t> ids;
    for (const auto& entry : entries)
        ids.push_back(entry.second.id);
    return ids;
}

std::vector<PageImage> inserted(std::vector<PageImage> images, const std::vector<std::pair<std::size_t, PageImage>>& entries)
{
    for (const auto& [index, image] : entries) {
        const auto position = std::min(index, images.size());
        images.insert(images.begin() + static_cast<std::ptrdiff_t>(position), image);
    }
    return images;
}

std::vector<PageImage> with_rects(std::vector<PageImage> images, const std::vector<ImageRectChange>& changes, bool forward)
{
    for (const ImageRectChange& change : changes)
        images = with_image_rect(std::move(images), change.id, forward ? change.after : change.before);
    return images;
}

std::vector<PageImage> forward_images(std::vector<PageImage> images, const Command& command)
{
    using Kind = Command::Kind;
    switch (command.kind) {
    case Kind::AddStrokes:
        return inserted(std::move(images), command.images);
    case Kind::RemoveStrokes:
        return images_without(images, entry_ids(command.images));
    case Kind::MoveStrokes:
        return shift_images(std::move(images), command.ids, command.delta_pt);
    case Kind::ReplaceStrokes:
    case Kind::ResizeImages:
        return with_rects(std::move(images), command.image_rects, true);
    case Kind::InsertPage:
    case Kind::DeletePage:
        break;
    }
    return images;
}

std::vector<PageImage> backward_images(std::vector<PageImage> images, const Command& command)
{
    using Kind = Command::Kind;
    switch (command.kind) {
    case Kind::AddStrokes:
        return images_without(images, entry_ids(command.images));
    case Kind::RemoveStrokes:
        return inserted(std::move(images), command.images);
    case Kind::MoveStrokes:
        return shift_images(std::move(images), command.ids, -command.delta_pt);
    case Kind::ReplaceStrokes:
    case Kind::ResizeImages:
        return with_rects(std::move(images), command.image_rects, false);
    case Kind::InsertPage:
    case Kind::DeletePage:
        break;
    }
    return images;
}

bool touches_images(const Command& command)
{
    return !command.images.empty() || !command.image_rects.empty() || command.kind == Command::Kind::MoveStrokes;
}

template <typename Transform>
Document transformed_images(Document document, const Command& command, Transform transform)
{
    if (!touches_images(command) || command.page < 0 || command.page >= static_cast<int>(document.pages.size()))
        return document;
    auto& images = document.pages[static_cast<std::size_t>(command.page)].images;
    images = transform(std::move(images), command);
    return document;
}

}

Document images_applied(Document document, const Command& command)
{
    return transformed_images(std::move(document), command, forward_images);
}

Document images_reverted(Document document, const Command& command)
{
    return transformed_images(std::move(document), command, backward_images);
}

std::vector<std::pair<std::size_t, PageImage>> indexed_images(const std::vector<PageImage>& images,
    const std::vector<std::uint64_t>& ids)
{
    std::vector<std::pair<std::size_t, PageImage>> entries;
    for (std::size_t i = 0; i < images.size(); ++i)
        if (std::find(ids.begin(), ids.end(), images[i].id) != ids.end())
            entries.emplace_back(i, images[i]);
    return entries;
}
