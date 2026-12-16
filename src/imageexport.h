#pragma once

#include "model.h"
#include "mupdfcontext.h"
#include <QString>
#include <optional>
#include <string>

std::string image_xobject_name(const PageImage& image);
std::string image_draw_ops(const Page& page);
std::optional<QString> add_image_xobjects(fz_context* ctx, pdf_document* out, int out_index, const Page& page);
