#pragma once

#include "model.h"
#include <QImage>
#include <QPolygonF>
#include <QRectF>
#include <QSizeF>
#include <cstdint>
#include <optional>
#include <vector>

class QMimeData;

inline constexpr int max_image_side_px = 2500;
inline constexpr double max_image_page_fraction = 0.6;

QImage limited_image(QImage image, int max_side = max_image_side_px);
QByteArray encode_png(const QImage& image);
QImage decode_png(const QByteArray& png);
QSizeF fitted_image_size(QSizeF image_px, QSizeF page_pt);
QRectF placed_image_rect(QSizeF size_pt, QPointF center_pt, QSizeF page_pt);
std::optional<PageImage> page_image_from(const QImage& image, QPointF center_pt, QSizeF page_pt);
std::vector<QImage> images_from_mime(const QMimeData& mime);
bool mime_has_images(const QMimeData& mime);

bool contains_image_id(const std::vector<PageImage>& images, std::uint64_t id);
std::vector<PageImage> images_with(const std::vector<PageImage>& images, const std::vector<std::uint64_t>& ids);
std::vector<PageImage> images_without(const std::vector<PageImage>& images, const std::vector<std::uint64_t>& ids);
std::vector<std::uint64_t> image_ids(const std::vector<PageImage>& images);
std::optional<std::uint64_t> image_at(const std::vector<PageImage>& images, QPointF point);
std::vector<std::uint64_t> images_in_polygon(const std::vector<PageImage>& images, const QPolygonF& polygon);
QRectF images_bounds(const std::vector<PageImage>& images, const std::vector<std::uint64_t>& ids);
std::vector<PageImage> shift_images(std::vector<PageImage> images, const std::vector<std::uint64_t>& ids, QPointF delta);
std::vector<PageImage> with_image_rect(std::vector<PageImage> images, std::uint64_t id, const QRectF& rect);

std::vector<QPointF> image_corners(const QRectF& rect);
int corner_near(const QRectF& rect, QPointF point, double radius);
QRectF resized_keeping_aspect(const QRectF& rect, int corner, QPointF point, double min_side);
