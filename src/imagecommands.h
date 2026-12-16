#pragma once

#include "documentstore.h"
#include "model.h"

Document images_applied(Document document, const Command& command);
Document images_reverted(Document document, const Command& command);
std::vector<std::pair<std::size_t, PageImage>> indexed_images(const std::vector<PageImage>& images,
    const std::vector<std::uint64_t>& ids);
