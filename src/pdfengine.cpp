#include "pdfengine.h"

#include "mupdfcontext.h"

#include <QThreadPool>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <utility>

namespace {

constexpr int max_image_side = 16384;

using PageKey = std::pair<QString, int>;

std::optional<QSizeF> page_size(fz_context* ctx, fz_document* document, int page_index)
{
    fz_page* raw_page = nullptr;
    fz_rect bounds{};
    const auto error = fz_guarded(ctx, [&] {
        raw_page = fz_load_page(ctx, document, page_index);
        bounds = fz_bound_page(ctx, raw_page);
    });
    const auto page = fz_own<fz_drop_page>(ctx, raw_page);
    if (error)
        return std::nullopt;
    return QSizeF(bounds.x1 - bounds.x0, bounds.y1 - bounds.y0);
}

std::optional<int> page_count(fz_context* ctx, fz_document* document)
{
    int count = 0;
    if (fz_guarded(ctx, [&] { count = fz_count_pages(ctx, document); }))
        return std::nullopt;
    return count;
}

bool valid_pixel_rect(const fz_irect& rect)
{
    const int width = rect.x1 - rect.x0;
    const int height = rect.y1 - rect.y0;
    return width > 0 && height > 0 && width <= max_image_side && height <= max_image_side;
}

QImage draw_page(fz_context* ctx, fz_page* page, fz_matrix ctm, fz_irect rect)
{
    QImage image(rect.x1 - rect.x0, rect.y1 - rect.y0, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull())
        return {};
    image.fill(Qt::white);
    unsigned char* samples = image.bits();
    fz_pixmap* raw_pixmap = nullptr;
    fz_device* raw_device = nullptr;
    const auto error = fz_guarded(ctx, [&] {
        raw_pixmap = fz_new_pixmap_with_bbox_and_data(ctx, fz_device_bgr(ctx), rect, nullptr, 1, samples);
        raw_device = fz_new_draw_device(ctx, fz_identity, raw_pixmap);
        fz_run_page(ctx, page, raw_device, ctm, nullptr);
        fz_close_device(ctx, raw_device);
    });
    const auto pixmap = fz_own<fz_drop_pixmap>(ctx, raw_pixmap);
    const auto device = fz_own<fz_drop_device>(ctx, raw_device);
    if (error)
        return {};
    return image;
}

}

std::optional<PdfInfo> load_pdf_info(const QString& path)
{
    fz_context* ctx = thread_context();
    fz_document* document = thread_document(path);
    if (ctx == nullptr || document == nullptr)
        return std::nullopt;
    const std::optional<int> count = page_count(ctx, document);
    if (!count)
        return std::nullopt;
    PdfInfo info;
    info.page_sizes_pt.reserve(*count);
    for (int i = 0; i < *count; ++i) {
        const std::optional<QSizeF> size = page_size(ctx, document, i);
        if (!size)
            return std::nullopt;
        info.page_sizes_pt.push_back(*size);
    }
    return info;
}

QImage render_pdf_page(const QString& path, int page_index, float pixels_per_point)
{
    fz_context* ctx = thread_context();
    fz_document* document = thread_document(path);
    if (ctx == nullptr || document == nullptr || page_index < 0 || !(pixels_per_point > 0))
        return {};
    fz_page* raw_page = nullptr;
    fz_rect bounds{};
    const auto error = fz_guarded(ctx, [&] {
        raw_page = fz_load_page(ctx, document, page_index);
        bounds = fz_bound_page(ctx, raw_page);
    });
    const auto page = fz_own<fz_drop_page>(ctx, raw_page);
    if (error)
        return {};
    const fz_matrix ctm = fz_scale(pixels_per_point, pixels_per_point);
    const fz_irect rect = fz_round_rect(fz_transform_rect(bounds, ctm));
    if (!valid_pixel_rect(rect))
        return {};
    return draw_page(ctx, page.get(), ctm, rect);
}

struct PageRenderer::Impl {
    QThreadPool pool;
    std::mutex mutex;
    std::map<PageKey, float> pending;
    std::atomic<std::uint64_t> epoch{0};
};

PageRenderer::PageRenderer(QObject* parent)
    : QObject(parent)
    , impl(std::make_unique<Impl>())
{
    impl->pool.setMaxThreadCount(std::clamp(QThread::idealThreadCount() - 1, 2, 3));
    impl->pool.setExpiryTimeout(-1);
}

PageRenderer::~PageRenderer()
{
    cancel_all();
    impl->pool.waitForDone();
}

void PageRenderer::request(const QString& path, int page_index, float pixels_per_point)
{
    PageKey key(path, page_index);
    bool idle = false;
    {
        const std::lock_guard lock(impl->mutex);
        idle = !impl->pending.contains(key);
        impl->pending.insert_or_assign(key, pixels_per_point);
    }
    if (!idle)
        return;
    impl->pool.start([this, key = std::move(key)] {
        std::optional<float> scale;
        {
            const std::lock_guard lock(impl->mutex);
            const auto found = impl->pending.find(key);
            if (found == impl->pending.end())
                return;
            scale = found->second;
            impl->pending.erase(found);
        }
        const std::uint64_t epoch = impl->epoch.load();
        QImage image = render_pdf_page(key.first, key.second, *scale);
        if (image.isNull())
            return;
        QMetaObject::invokeMethod(
            this,
            [this, key, scale, epoch, image = std::move(image)] {
                if (epoch == impl->epoch.load())
                    emit rendered(key.first, key.second, *scale, image);
            },
            Qt::QueuedConnection);
    });
}

void PageRenderer::cancel_all()
{
    const std::lock_guard lock(impl->mutex);
    impl->pending.clear();
    impl->epoch.fetch_add(1);
    impl->pool.clear();
}
