#include "exporter.h"

#include "imageexport.h"
#include "mupdfcontext.h"
#include "pagetemplate.h"
#include "strokeoutline.h"

#include <QFile>
#include <QFileInfo>
#include <QTransform>
#include <algorithm>
#include <filesystem>
#include <format>
#include <string>
#include <system_error>

namespace {

constexpr const char* highlighter_state = "QuillHL";
constexpr double highlighter_alpha = 0.35;

using PdfDocumentPtr = FzPtr<pdf_document, pdf_drop_document>;
using GraftMapPtr = FzPtr<pdf_graft_map, pdf_drop_graft_map>;
using BufferPtr = FzPtr<fz_buffer, fz_drop_buffer>;
using ObjectPtr = FzPtr<pdf_obj, pdf_drop_obj>;

std::string number(double value)
{
    return std::format("{:.3f}", value);
}

std::string matrix_operator(const QTransform& transform)
{
    return std::format("{} {} {} {} {} {} cm\n", number(transform.m11()), number(transform.m12()),
        number(transform.m21()), number(transform.m22()), number(transform.dx()), number(transform.dy()));
}

std::string color_operator(std::uint32_t argb)
{
    const auto channel = [argb](int shift) { return number(((argb >> shift) & 0xff) / 255.0); };
    return std::format("{} {} {} rg\n", channel(16), channel(8), channel(0));
}

std::string polygon_fill(const std::vector<QPointF>& polygon)
{
    if (polygon.size() < 3)
        return {};
    std::string ops = std::format("{} {} m\n", number(polygon.front().x()), number(polygon.front().y()));
    for (std::size_t i = 1; i < polygon.size(); ++i)
        ops += std::format("{} {} l\n", number(polygon[i].x()), number(polygon[i].y()));
    return ops + "h f\n";
}

std::string strokes_of_kind(const std::vector<Stroke>& strokes, StrokeKind kind)
{
    std::string ops;
    for (const Stroke& stroke : strokes) {
        if (stroke.kind == kind)
            ops += color_operator(stroke.argb) + polygon_fill(stroke_outline(stroke));
    }
    return ops;
}

std::uint32_t alpha_of(const Stroke& stroke)
{
    return stroke.argb >> 24;
}

std::string alpha_state_name(std::uint32_t alpha)
{
    return std::format("QuillA{}", alpha);
}

std::string fill_strokes(const std::vector<Stroke>& strokes)
{
    std::string ops;
    for (const Stroke& stroke : strokes) {
        if (stroke.kind != StrokeKind::Fill || alpha_of(stroke) == 0)
            continue;
        const std::string body = color_operator(stroke.argb) + polygon_fill(stroke_outline(stroke));
        ops += alpha_of(stroke) == 0xff ? body : std::format("q /{} gs\n{}Q\n", alpha_state_name(alpha_of(stroke)), body);
    }
    return ops;
}

std::vector<std::uint32_t> fill_alphas(const Page& page)
{
    std::vector<std::uint32_t> alphas;
    for (const Stroke& stroke : page.strokes) {
        const std::uint32_t alpha = alpha_of(stroke);
        if (stroke.kind == StrokeKind::Fill && alpha != 0xff && std::ranges::find(alphas, alpha) == alphas.end())
            alphas.push_back(alpha);
    }
    return alphas;
}

std::string template_content(const Page& page)
{
    const std::vector<QLineF> lines = template_lines(page.page_template, QSizeF(page.width_pt, page.height_pt));
    if (lines.empty())
        return {};
    std::string ops = std::format("{} G {} w\n", number(template_line_gray), number(template_line_width_pt));
    for (const QLineF& line : lines)
        ops += std::format("{} {} m {} {} l\n", number(line.x1()), number(line.y1()), number(line.x2()), number(line.y2()));
    return ops + "S\n";
}

std::string page_overlay(const Page& page, const QTransform& model_to_pdf)
{
    const std::string highlights = strokes_of_kind(page.strokes, StrokeKind::Highlighter);
    const std::string fills = fill_strokes(page.strokes);
    const std::string ink = strokes_of_kind(page.strokes, StrokeKind::Pen);
    const std::string lines = page.pdf_index < 0 ? template_content(page) : std::string();
    const std::string images = image_draw_ops(page);
    if (highlights.empty() && fills.empty() && ink.empty() && lines.empty() && images.empty())
        return {};
    std::string ops = "q\n" + matrix_operator(model_to_pdf) + lines + images;
    if (!highlights.empty())
        ops += std::format("q /{} gs\n{}Q\n", highlighter_state, highlights);
    return ops + fills + ink + "Q\n";
}

QTransform to_qtransform(fz_matrix matrix)
{
    return QTransform(matrix.a, matrix.b, matrix.c, matrix.d, matrix.e, matrix.f);
}

pdf_obj* add_alpha_state_inplace(fz_context* ctx, pdf_obj* states, const char* name, double alpha)
{
    pdf_obj* state = pdf_dict_puts_dict(ctx, states, name, 4);
    pdf_dict_put(ctx, state, PDF_NAME(Type), PDF_NAME(ExtGState));
    pdf_dict_put_real(ctx, state, PDF_NAME(ca), alpha);
    pdf_dict_put_real(ctx, state, PDF_NAME(CA), alpha);
    return state;
}

void add_graphics_states_inplace(fz_context* ctx, pdf_obj* resources, const std::vector<std::uint32_t>& fill_alphas)
{
    pdf_obj* states = pdf_dict_get(ctx, resources, PDF_NAME(ExtGState));
    if (states == nullptr)
        states = pdf_dict_put_dict(ctx, resources, PDF_NAME(ExtGState), 1);
    pdf_obj* highlighter = add_alpha_state_inplace(ctx, states, highlighter_state, highlighter_alpha);
    pdf_dict_put(ctx, highlighter, PDF_NAME(BM), PDF_NAME(Multiply));
    for (const std::uint32_t alpha : fill_alphas)
        add_alpha_state_inplace(ctx, states, alpha_state_name(alpha).c_str(), alpha / 255.0);
}

std::optional<BufferPtr> buffer_from(fz_context* ctx, const std::string& data)
{
    fz_buffer* raw = nullptr;
    const auto bytes = reinterpret_cast<const unsigned char*>(data.data());
    const auto error = fz_guarded(ctx, [&] { raw = fz_new_buffer_from_copied_data(ctx, bytes, data.size()); });
    BufferPtr buffer = fz_own<fz_drop_buffer>(ctx, raw);
    if (error)
        return std::nullopt;
    return buffer;
}

std::optional<QString> append_blank_page(fz_context* ctx, pdf_document* out, const Page& page)
{
    const QTransform model_to_pdf(1, 0, 0, -1, 0, page.height_pt);
    const std::optional<BufferPtr> contents = buffer_from(ctx, page_overlay(page, model_to_pdf));
    if (!contents)
        return QStringLiteral("out of memory");
    const fz_rect mediabox{0, 0, page.width_pt, page.height_pt};
    pdf_obj* raw_resources = nullptr;
    pdf_obj* raw_page = nullptr;
    const auto error = fz_guarded(ctx, [&] {
        raw_resources = pdf_new_dict(ctx, out, 1);
        add_graphics_states_inplace(ctx, raw_resources, fill_alphas(page));
        raw_page = pdf_add_page(ctx, out, mediabox, 0, raw_resources, contents->get());
        pdf_insert_page(ctx, out, -1, raw_page);
    });
    const auto resources = fz_own<pdf_drop_obj>(ctx, raw_resources);
    const auto page_object = fz_own<pdf_drop_obj>(ctx, raw_page);
    if (error)
        return error;
    return add_image_xobjects(ctx, out, -1, page);
}

std::optional<QTransform> source_model_to_pdf(fz_context* ctx, pdf_document* source, int page_index)
{
    pdf_page* raw_page = nullptr;
    fz_rect bounds{};
    fz_matrix ctm = fz_identity;
    const auto error = fz_guarded(ctx, [&] {
        raw_page = pdf_load_page(ctx, source, page_index);
        pdf_page_transform(ctx, raw_page, nullptr, &ctm);
        bounds = fz_bound_page(ctx, &raw_page->super);
    });
    const auto page = fz_own<pdf_drop_page>(ctx, raw_page);
    if (error)
        return std::nullopt;
    const fz_matrix model_to_device = fz_translate(bounds.x0, bounds.y0);
    return to_qtransform(fz_concat(model_to_device, fz_invert_matrix(ctm)));
}

struct Wrapping {
    fz_buffer* prefix = nullptr;
    fz_buffer* suffix = nullptr;
    std::vector<std::uint32_t> fill_alphas;
};

void wrap_contents_inplace(fz_context* ctx, pdf_document* out, pdf_obj* page_object, pdf_obj* contents, const Wrapping& wrapping)
{
    pdf_obj* original = pdf_dict_get(ctx, page_object, PDF_NAME(Contents));
    pdf_array_push_drop(ctx, contents, pdf_add_stream(ctx, out, wrapping.prefix, nullptr, 0));
    if (pdf_is_array(ctx, original)) {
        const int count = pdf_array_len(ctx, original);
        for (int i = 0; i < count; ++i)
            pdf_array_push(ctx, contents, pdf_array_get(ctx, original, i));
    } else if (original != nullptr) {
        pdf_array_push(ctx, contents, original);
    }
    pdf_array_push_drop(ctx, contents, pdf_add_stream(ctx, out, wrapping.suffix, nullptr, 0));
    pdf_dict_put(ctx, page_object, PDF_NAME(Contents), contents);
    pdf_obj* resources = pdf_dict_get_inheritable(ctx, page_object, PDF_NAME(Resources));
    if (resources == nullptr)
        resources = pdf_dict_put_dict(ctx, page_object, PDF_NAME(Resources), 1);
    add_graphics_states_inplace(ctx, resources, wrapping.fill_alphas);
}

std::optional<QString> overlay_grafted_page(fz_context* ctx, pdf_document* out, int out_index, const Page& page, const QTransform& model_to_pdf)
{
    const std::optional<BufferPtr> prefix = buffer_from(ctx, "q\n");
    const std::optional<BufferPtr> suffix = buffer_from(ctx, "Q\n" + page_overlay(page, model_to_pdf));
    if (!prefix || !suffix)
        return QStringLiteral("out of memory");
    pdf_obj* raw_contents = nullptr;
    const auto error = fz_guarded(ctx, [&] {
        pdf_obj* page_object = pdf_lookup_page_obj(ctx, out, out_index);
        raw_contents = pdf_new_array(ctx, out, 3);
        wrap_contents_inplace(ctx, out, page_object, raw_contents, {prefix->get(), suffix->get(), fill_alphas(page)});
    });
    const auto contents = fz_own<pdf_drop_obj>(ctx, raw_contents);
    if (error)
        return error;
    return add_image_xobjects(ctx, out, out_index, page);
}

std::optional<QString> append_source_page(fz_context* ctx, pdf_document* out, pdf_graft_map* map, pdf_document* source, const Page& page)
{
    int out_index = 0;
    const auto error = fz_guarded(ctx, [&] {
        pdf_graft_mapped_page(ctx, map, -1, source, page.pdf_index);
        out_index = pdf_count_pages(ctx, out) - 1;
    });
    if (error)
        return error;
    if (page.strokes.empty() && page.images.empty())
        return std::nullopt;
    const std::optional<QTransform> model_to_pdf = source_model_to_pdf(ctx, source, page.pdf_index);
    if (!model_to_pdf)
        return QStringLiteral("cannot load source page %1").arg(page.pdf_index + 1);
    return overlay_grafted_page(ctx, out, out_index, page, *model_to_pdf);
}

bool needs_source(const Document& document)
{
    return std::ranges::any_of(document.pages, [](const Page& page) { return page.pdf_index >= 0; });
}

std::optional<QString> validate(const Document& document, const QString& out_path)
{
    if (out_path.isEmpty())
        return QStringLiteral("no output path");
    if (document.pages.empty())
        return QStringLiteral("document has no pages");
    if (!needs_source(document))
        return std::nullopt;
    if (document.pdf_path.isEmpty())
        return QStringLiteral("document has PDF pages but no PDF path");
    const QFileInfo source(document.pdf_path);
    const QFileInfo target(out_path);
    if (target.exists() && source.canonicalFilePath() == target.canonicalFilePath())
        return QStringLiteral("refusing to overwrite the source PDF");
    return std::nullopt;
}

std::optional<PdfDocumentPtr> open_source(fz_context* ctx, const Document& document)
{
    if (!needs_source(document))
        return PdfDocumentPtr(nullptr, {ctx});
    const QByteArray path = QFile::encodeName(document.pdf_path);
    pdf_document* raw = nullptr;
    const auto error = fz_guarded(ctx, [&] { raw = pdf_open_document(ctx, path.constData()); });
    PdfDocumentPtr source = fz_own<pdf_drop_document>(ctx, raw);
    if (error)
        return std::nullopt;
    return source;
}

std::optional<QString> check_page_indices(fz_context* ctx, const Document& document, pdf_document* source)
{
    if (source == nullptr)
        return std::nullopt;
    int count = 0;
    if (const auto error = fz_guarded(ctx, [&] { count = pdf_count_pages(ctx, source); }))
        return error;
    for (const Page& page : document.pages) {
        if (page.pdf_index >= count)
            return QStringLiteral("page %1 does not exist in the source PDF").arg(page.pdf_index + 1);
    }
    return std::nullopt;
}

std::optional<QString> append_pages(fz_context* ctx, pdf_document* out, pdf_document* source, const Document& document)
{
    pdf_graft_map* raw_map = nullptr;
    if (const auto error = fz_guarded(ctx, [&] { raw_map = pdf_new_graft_map(ctx, out); }))
        return error;
    const GraftMapPtr map = fz_own<pdf_drop_graft_map>(ctx, raw_map);
    for (const Page& page : document.pages) {
        const auto error = page.pdf_index >= 0 ? append_source_page(ctx, out, map.get(), source, page) : append_blank_page(ctx, out, page);
        if (error)
            return error;
    }
    return std::nullopt;
}

std::optional<QString> save_atomically(fz_context* ctx, pdf_document* out, const QString& out_path)
{
    const QString temporary = out_path + QStringLiteral(".tmp");
    const QByteArray encoded = QFile::encodeName(temporary);
    pdf_write_options options = pdf_default_write_options;
    options.do_compress = 1;
    options.do_garbage = 1;
    if (const auto error = fz_guarded(ctx, [&] { pdf_save_document(ctx, out, encoded.constData(), &options); })) {
        QFile::remove(temporary);
        return error;
    }
    std::error_code failure;
    std::filesystem::rename(encoded.toStdString(), QFile::encodeName(out_path).toStdString(), failure);
    if (!failure)
        return std::nullopt;
    QFile::remove(temporary);
    return QString::fromStdString(failure.message());
}

}

std::optional<QString> export_pdf(const Document& document, const QString& out_path)
{
    if (const auto invalid = validate(document, out_path))
        return invalid;
    fz_context* ctx = thread_context();
    if (ctx == nullptr)
        return QStringLiteral("cannot create MuPDF context");
    const std::optional<PdfDocumentPtr> source = open_source(ctx, document);
    if (!source)
        return QStringLiteral("cannot open %1").arg(document.pdf_path);
    if (const auto error = check_page_indices(ctx, document, source->get()))
        return error;
    pdf_document* raw_out = nullptr;
    if (const auto error = fz_guarded(ctx, [&] { raw_out = pdf_create_document(ctx); }))
        return error;
    const PdfDocumentPtr out = fz_own<pdf_drop_document>(ctx, raw_out);
    if (const auto error = append_pages(ctx, out.get(), source->get(), document))
        return error;
    return save_atomically(ctx, out.get(), out_path);
}
