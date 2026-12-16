#include "imagenodes.h"

#include "pageimages.h"
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGNode>

namespace {

void clear_children_inplace(QSGNode* layer)
{
    while (QSGNode* child = layer->firstChild()) {
        layer->removeChildNode(child);
        delete child;
    }
}

QSGImageNode* image_node(QQuickWindow* window, QSGTexture* texture, const QRectF& rect)
{
    QSGImageNode* node = window->createImageNode();
    node->setOwnsTexture(false);
    node->setFiltering(QSGTexture::Linear);
    node->setTexture(texture);
    node->setRect(rect);
    return node;
}

std::vector<InkVertex> square_lines(QPointF center, double half)
{
    const auto left = static_cast<float>(center.x() - half);
    const auto right = static_cast<float>(center.x() + half);
    const auto top = static_cast<float>(center.y() - half);
    const auto bottom = static_cast<float>(center.y() + half);
    return {{left, top}, {right, top}, {right, top}, {right, bottom}, {right, bottom}, {left, bottom}, {left, bottom},
        {left, top}};
}

}

ImageLayerKey image_layer_key(const std::vector<PageImage>& images)
{
    ImageLayerKey key;
    key.reserve(images.size());
    for (const PageImage& image : images)
        key.emplace_back(image.id, image.rect_pt);
    return key;
}

void ensure_textures_inplace(ImageTextures& textures, QQuickWindow* window, const std::vector<PageImage>& images)
{
    for (const PageImage& image : images) {
        if (textures.by_id.contains(image.id))
            continue;
        const QImage decoded = decode_png(image.png);
        if (decoded.isNull())
            continue;
        textures.by_id.emplace(image.id, std::unique_ptr<QSGTexture>(window->createTextureFromImage(decoded)));
    }
}

void prune_textures_inplace(ImageTextures& textures, const std::set<std::uint64_t>& keep)
{
    std::erase_if(textures.by_id, [&keep](const auto& entry) { return !keep.contains(entry.first); });
}

void fill_image_layer_inplace(QSGNode* layer, QQuickWindow* window, const ImageTextures& textures,
    const std::vector<PageImage>& images)
{
    clear_children_inplace(layer);
    for (const PageImage& image : images) {
        const auto found = textures.by_id.find(image.id);
        if (found != textures.by_id.end())
            layer->appendChildNode(image_node(window, found->second.get(), image.rect_pt));
    }
}

std::vector<InkVertex> handle_squares(const QRectF& rect, double half)
{
    std::vector<InkVertex> lines;
    for (const QPointF& corner : image_corners(rect)) {
        const std::vector<InkVertex> square = square_lines(corner, half);
        lines.insert(lines.end(), square.begin(), square.end());
    }
    return lines;
}
