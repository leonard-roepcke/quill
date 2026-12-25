#include "pageimages.h"

#include <QBuffer>
#include <QMimeData>
#include <QUrl>
#include <algorithm>
#include <cmath>

namespace {

bool listed(const std::vector<std::uint64_t>& ids, std::uint64_t id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

QImage image_from_url(const QUrl& url)
{
    if (url.scheme() == "content")
        return QImage(url.toString(QUrl::FullyEncoded));
    if (!url.isLocalFile())
        return {};
    return QImage(url.toLocalFile());
}

}

QImage limited_image(QImage image, int max_side)
{
    if (image.isNull() || std::max(image.width(), image.height()) <= max_side)
        return image;
    return image.scaled(max_side, max_side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

QByteArray encode_png(const QImage& image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    limited_image(image).save(&buffer, "PNG");
    return bytes;
}

QImage decode_png(const QByteArray& png)
{
    return QImage::fromData(png, "PNG");
}

QSizeF fitted_image_size(QSizeF image_px, QSizeF page_pt)
{
    if (image_px.isEmpty() || page_pt.isEmpty())
        return {};
    const double max_width = page_pt.width() * max_image_page_fraction;
    const double max_height = page_pt.height() * max_image_page_fraction;
    const double scale = std::min({1.0, max_width / image_px.width(), max_height / image_px.height()});
    return image_px * scale;
}

QRectF placed_image_rect(QSizeF size_pt, QPointF center_pt, QSizeF page_pt)
{
    const double left = std::clamp(center_pt.x() - size_pt.width() / 2, 0.0, std::max(0.0, page_pt.width() - size_pt.width()));
    const double top = std::clamp(center_pt.y() - size_pt.height() / 2, 0.0, std::max(0.0, page_pt.height() - size_pt.height()));
    return QRectF(QPointF(left, top), size_pt);
}

std::optional<PageImage> page_image_from(const QImage& image, QPointF center_pt, QSizeF page_pt)
{
    if (image.isNull())
        return std::nullopt;
    const QSizeF size = fitted_image_size(QSizeF(image.size()), page_pt);
    if (size.isEmpty())
        return std::nullopt;
    PageImage result;
    result.rect_pt = placed_image_rect(size, center_pt, page_pt);
    result.png = encode_png(image);
    if (result.png.isEmpty())
        return std::nullopt;
    return result;
}

std::vector<QImage> images_from_mime(const QMimeData& mime)
{
    std::vector<QImage> images;
    if (mime.hasImage()) {
        const QImage image = qvariant_cast<QImage>(mime.imageData());
        if (!image.isNull())
            images.push_back(image);
    }
    if (!images.empty() || !mime.hasUrls())
        return images;
    for (const QUrl& url : mime.urls()) {
        QImage image = image_from_url(url);
        if (!image.isNull())
            images.push_back(std::move(image));
    }
    return images;
}

bool mime_has_images(const QMimeData& mime)
{
    if (mime.hasImage())
        return true;
    const QList<QUrl> urls = mime.urls();
    return std::any_of(urls.begin(), urls.end(), [](const QUrl& url) { return url.isLocalFile(); });
}

bool contains_image_id(const std::vector<PageImage>& images, std::uint64_t id)
{
    return std::any_of(images.begin(), images.end(), [id](const PageImage& image) { return image.id == id; });
}

std::vector<PageImage> images_with(const std::vector<PageImage>& images, const std::vector<std::uint64_t>& ids)
{
    std::vector<PageImage> result;
    for (const PageImage& image : images)
        if (listed(ids, image.id))
            result.push_back(image);
    return result;
}

std::vector<PageImage> images_without(const std::vector<PageImage>& images, const std::vector<std::uint64_t>& ids)
{
    std::vector<PageImage> result;
    for (const PageImage& image : images)
        if (!listed(ids, image.id))
            result.push_back(image);
    return result;
}

std::vector<std::uint64_t> image_ids(const std::vector<PageImage>& images)
{
    std::vector<std::uint64_t> ids;
    ids.reserve(images.size());
    for (const PageImage& image : images)
        ids.push_back(image.id);
    return ids;
}

std::optional<std::uint64_t> image_at(const std::vector<PageImage>& images, QPointF point)
{
    const auto found = std::find_if(images.rbegin(), images.rend(),
        [point](const PageImage& image) { return image.rect_pt.contains(point); });
    if (found == images.rend())
        return std::nullopt;
    return found->id;
}

std::vector<std::uint64_t> images_in_polygon(const std::vector<PageImage>& images, const QPolygonF& polygon)
{
    std::vector<std::uint64_t> ids;
    if (polygon.size() < 3)
        return ids;
    for (const PageImage& image : images)
        if (polygon.containsPoint(image.rect_pt.center(), Qt::OddEvenFill))
            ids.push_back(image.id);
    return ids;
}

QRectF images_bounds(const std::vector<PageImage>& images, const std::vector<std::uint64_t>& ids)
{
    QRectF bounds;
    for (const PageImage& image : images)
        if (listed(ids, image.id))
            bounds = bounds.united(image.rect_pt);
    return bounds;
}

std::vector<PageImage> shift_images(std::vector<PageImage> images, const std::vector<std::uint64_t>& ids, QPointF delta)
{
    for (PageImage& image : images)
        if (listed(ids, image.id))
            image.rect_pt.translate(delta);
    return images;
}

std::vector<PageImage> with_image_rect(std::vector<PageImage> images, std::uint64_t id, const QRectF& rect)
{
    for (PageImage& image : images)
        if (image.id == id)
            image.rect_pt = rect;
    return images;
}

std::vector<QPointF> image_corners(const QRectF& rect)
{
    return {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()};
}

int corner_near(const QRectF& rect, QPointF point, double radius)
{
    const std::vector<QPointF> corners = image_corners(rect);
    for (std::size_t i = 0; i < corners.size(); ++i)
        if (std::hypot(point.x() - corners[i].x(), point.y() - corners[i].y()) <= radius)
            return static_cast<int>(i);
    return -1;
}

QRectF resized_keeping_aspect(const QRectF& rect, int corner, QPointF point, double min_side)
{
    if (corner < 0 || corner > 3 || rect.isEmpty())
        return rect;
    const QPointF anchor = image_corners(rect)[static_cast<std::size_t>((corner + 2) % 4)];
    const QPointF dragged = image_corners(rect)[static_cast<std::size_t>(corner)];
    const double sign_x = dragged.x() >= anchor.x() ? 1.0 : -1.0;
    const double sign_y = dragged.y() >= anchor.y() ? 1.0 : -1.0;
    const double scale_x = (point.x() - anchor.x()) * sign_x / rect.width();
    const double scale_y = (point.y() - anchor.y()) * sign_y / rect.height();
    const double min_scale = min_side / std::min(rect.width(), rect.height());
    const double scale = std::max(std::max(scale_x, scale_y), min_scale);
    const QPointF far(anchor.x() + sign_x * rect.width() * scale, anchor.y() + sign_y * rect.height() * scale);
    return QRectF(anchor, far).normalized();
}
