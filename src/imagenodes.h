#pragma once

#include "model.h"
#include "strokegeometry.h"
#include <QRectF>
#include <QSGTexture>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

class QQuickWindow;
class QSGNode;

struct ImageTextures {
    std::map<std::uint64_t, std::unique_ptr<QSGTexture>> by_id;
};

using ImageLayerKey = std::vector<std::pair<std::uint64_t, QRectF>>;

ImageLayerKey image_layer_key(const std::vector<PageImage>& images);
void ensure_textures_inplace(ImageTextures& textures, QQuickWindow* window, const std::vector<PageImage>& images);
void prune_textures_inplace(ImageTextures& textures, const std::set<std::uint64_t>& keep);
void fill_image_layer_inplace(QSGNode* layer, QQuickWindow* window, const ImageTextures& textures,
    const std::vector<PageImage>& images);
std::vector<InkVertex> handle_squares(const QRectF& rect, double half);
