#include "imageexport.h"

#include <format>

namespace {

using BufferPtr = FzPtr<fz_buffer, fz_drop_buffer>;
using ImagePtr = FzPtr<fz_image, fz_drop_image>;
using ObjectPtr = FzPtr<pdf_obj, pdf_drop_obj>;

std::string number(double value)
{
    return std::format("{:.3f}", value);
}

std::optional<ObjectPtr> image_object(fz_context* ctx, pdf_document* out, const PageImage& image)
{
    fz_buffer* raw_buffer = nullptr;
    const auto bytes = reinterpret_cast<const unsigned char*>(image.png.constData());
    const auto buffer_error = fz_guarded(ctx, [&] {
        raw_buffer = fz_new_buffer_from_copied_data(ctx, bytes, static_cast<std::size_t>(image.png.size()));
    });
    const BufferPtr buffer = fz_own<fz_drop_buffer>(ctx, raw_buffer);
    if (buffer_error)
        return std::nullopt;
    fz_image* raw_image = nullptr;
    const auto image_error = fz_guarded(ctx, [&] { raw_image = fz_new_image_from_buffer(ctx, buffer.get()); });
    const ImagePtr decoded = fz_own<fz_drop_image>(ctx, raw_image);
    if (image_error)
        return std::nullopt;
    pdf_obj* raw_object = nullptr;
    const auto add_error = fz_guarded(ctx, [&] { raw_object = pdf_add_image(ctx, out, decoded.get()); });
    ObjectPtr object = fz_own<pdf_drop_obj>(ctx, raw_object);
    if (add_error)
        return std::nullopt;
    return object;
}

pdf_obj* xobject_dict(fz_context* ctx, pdf_document* out, int out_index)
{
    const int index = out_index < 0 ? pdf_count_pages(ctx, out) - 1 : out_index;
    pdf_obj* page_object = pdf_lookup_page_obj(ctx, out, index);
    pdf_obj* resources = pdf_dict_get_inheritable(ctx, page_object, PDF_NAME(Resources));
    if (resources == nullptr)
        resources = pdf_dict_put_dict(ctx, page_object, PDF_NAME(Resources), 1);
    pdf_obj* xobjects = pdf_dict_get(ctx, resources, PDF_NAME(XObject));
    if (xobjects == nullptr)
        xobjects = pdf_dict_put_dict(ctx, resources, PDF_NAME(XObject), 1);
    return xobjects;
}

}

std::string image_xobject_name(const PageImage& image)
{
    return std::format("QuillImg{}", image.id);
}

std::string image_draw_ops(const Page& page)
{
    std::string ops;
    for (const PageImage& image : page.images) {
        const QRectF& rect = image.rect_pt;
        ops += std::format("q {} 0 0 {} {} {} cm /{} Do Q\n", number(rect.width()), number(-rect.height()), number(rect.x()),
            number(rect.bottom()), image_xobject_name(image));
    }
    return ops;
}

std::optional<QString> add_image_xobjects(fz_context* ctx, pdf_document* out, int out_index, const Page& page)
{
    if (page.images.empty())
        return std::nullopt;
    pdf_obj* xobjects = nullptr;
    if (const auto error = fz_guarded(ctx, [&] { xobjects = xobject_dict(ctx, out, out_index); }))
        return error;
    for (const PageImage& image : page.images) {
        const std::optional<ObjectPtr> object = image_object(ctx, out, image);
        if (!object)
            return QStringLiteral("cannot embed image %1").arg(image.id);
        const std::string name = image_xobject_name(image);
        if (const auto error = fz_guarded(ctx, [&] { pdf_dict_puts(ctx, xobjects, name.c_str(), object->get()); }))
            return error;
    }
    return std::nullopt;
}
