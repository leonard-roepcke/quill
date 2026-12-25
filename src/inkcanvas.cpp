#include "inkcanvas.h"

#include "documentstore.h"
#include "einkrender.h"
#include "geometry.h"
#include "imagenodes.h"
#include "pageimages.h"
#include "pagetemplate.h"
#include "pdfengine.h"
#include "shaperecognition.h"
#include <QMatrix4x4>
#include <QPolygonF>
#include <QQuickWindow>
#include <QSGClipNode>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGImageNode>
#include <QSGMaterialShader>
#include <QSGRectangleNode>
#include <QSGTransformNode>
#include <QSGVertexColorMaterial>
#include <QTabletEvent>
#include <QTouchEvent>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace {

constexpr double min_zoom = 0.1;
constexpr double max_zoom = 10.0;
constexpr qint64 eink_touch_step_ms = 120;
constexpr qint64 eink_repaint_ms = 40;
constexpr int page_node_margin = 3;
constexpr int eink_page_node_margin = 1;
constexpr double eraser_radius_px = 8.0;
constexpr double dash_px = 5.0;
constexpr qint64 pen_near_ms = 600;
constexpr qint64 flick_window_ms = 80;
constexpr double flick_min_speed = 0.25;
constexpr double flick_stop_speed = 0.02;
constexpr double flick_decay_ms = 325.0;
constexpr int live_min_capacity = 4096;
constexpr float placeholder_coordinate = -1e6f;
constexpr int highlighter_alpha = 0x66;
constexpr std::size_t min_spare_slots = 2;
constexpr std::size_t added_spare_slots = 6;
constexpr qint64 idle_after_ms = 400;
constexpr int hold_ms = 450;
constexpr int flash_ms = 140;
constexpr double hold_slop_px = 3.0;
constexpr double duplicate_offset_pt = 12.0;
constexpr double selection_pad_px = 4.0;
constexpr unsigned pen_fill_alpha = 0xf2;
constexpr double shape_snap_px = 10.0;
constexpr double tap_slop_px = 4.0;
constexpr double tap_radius_px = 6.0;
constexpr double handle_radius_px = 4.0;
constexpr double handle_ring_px = 5.5;
constexpr double handle_halo_px = 6.5;
constexpr double handle_hit_px = 14.0;
constexpr double min_scale = 0.05;
constexpr int handle_segments = 20;
constexpr const char* vertex_shader = ":/qt-project.org/scenegraph/shaders_ng/vertexcolor.vert.qsb";
constexpr const char* fragment_shader = ":/qt-project.org/scenegraph/shaders_ng/vertexcolor.frag.qsb";

using ColoredVertex = QSGGeometry::ColoredPoint2D;

struct Rgba {
    unsigned char red = 0;
    unsigned char green = 0;
    unsigned char blue = 0;
    unsigned char alpha = 255;
};

class DarkenShader : public QSGMaterialShader {
public:
    DarkenShader()
    {
        setShaderFileName(VertexStage, QString::fromLatin1(vertex_shader));
        setShaderFileName(FragmentStage, QString::fromLatin1(fragment_shader));
        setFlag(UpdatesGraphicsPipelineState);
    }

    bool updateUniformData(RenderState& state, QSGMaterial*, QSGMaterial*) override
    {
        QByteArray* buffer = state.uniformData();
        if (state.isMatrixDirty()) {
            const QMatrix4x4 matrix = state.combinedMatrix();
            std::memcpy(buffer->data(), matrix.constData(), 64);
        }
        if (state.isOpacityDirty()) {
            const float opacity = state.opacity();
            std::memcpy(buffer->data() + 64, &opacity, 4);
        }
        return true;
    }

    bool updateGraphicsPipelineState(RenderState&, GraphicsPipelineState* pipeline, QSGMaterial*, QSGMaterial*) override
    {
        pipeline->blendEnable = true;
        pipeline->srcColor = GraphicsPipelineState::One;
        pipeline->dstColor = GraphicsPipelineState::One;
        pipeline->opColor = GraphicsPipelineState::BlendOp::Min;
        pipeline->opAlpha = GraphicsPipelineState::BlendOp::Min;
        return true;
    }
};

class DarkenMaterial : public QSGMaterial {
public:
    DarkenMaterial() { setFlag(Blending); }
    QSGMaterialType* type() const override
    {
        static QSGMaterialType material_type;
        return &material_type;
    }
    QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override { return new DarkenShader; }
    int compare(const QSGMaterial*) const override { return 0; }
};

struct ChunkSlot {
    std::uint64_t key = 0;
    QSGGeometryNode* highlight = nullptr;
    QSGGeometryNode* fill = nullptr;
    QSGGeometryNode* pen = nullptr;
};

struct ChunkVertices {
    std::vector<ColoredVertex> highlight;
    std::vector<ColoredVertex> fill;
    std::vector<ColoredVertex> pen;
};

struct PageNodes {
    QSGTransformNode* transform = nullptr;
    QSGNode* image_slot = nullptr;
    QSGImageNode* image = nullptr;
    QSGNode* image_layer = nullptr;
    ImageLayerKey image_key;
    QSGNode* highlight_layer = nullptr;
    QSGGeometryNode* live_highlight = nullptr;
    QSGNode* fill_layer = nullptr;
    QSGGeometryNode* live_fill = nullptr;
    QSGNode* pen_layer = nullptr;
    QSGGeometryNode* live_pen = nullptr;
    std::vector<ChunkSlot> chunk_slots;
    bool built = false;
};

Rgba pen_rgba(std::uint32_t argb)
{
    const unsigned alpha = argb >> 24;
    const auto scale = [alpha](unsigned channel) { return static_cast<unsigned char>(channel * alpha / 255); };
    return {scale((argb >> 16) & 0xff), scale((argb >> 8) & 0xff), scale(argb & 0xff), static_cast<unsigned char>(alpha)};
}

Rgba highlight_rgba(std::uint32_t argb)
{
    const unsigned alpha = argb >> 24;
    const auto tint = [alpha](unsigned channel) {
        return static_cast<unsigned char>(255 - (255 - channel) * alpha / 255);
    };
    return {tint((argb >> 16) & 0xff), tint((argb >> 8) & 0xff), tint(argb & 0xff), 255};
}

Rgba rgba_for(StrokeKind kind, std::uint32_t argb)
{
    return kind == StrokeKind::Highlighter ? highlight_rgba(argb) : pen_rgba(argb);
}

Rgba rgba_of(const Stroke& stroke)
{
    return rgba_for(stroke.kind, stroke.argb);
}

Rgba flash_rgba(const Stroke& stroke, const QColor& accent)
{
    return rgba_for(stroke.kind, (accent.rgba() & 0x00ffffffU) | (stroke.argb & 0xff000000U));
}

std::uint32_t fill_argb(const QColor& color, bool highlighter)
{
    if (highlighter)
        return color.rgba();
    return (color.rgba() & 0x00ffffffU) | (pen_fill_alpha << 24);
}

ColoredVertex colored(InkVertex vertex, Rgba rgba)
{
    ColoredVertex result;
    result.set(vertex.x, vertex.y, rgba.red, rgba.green, rgba.blue, rgba.alpha);
    return result;
}

std::vector<ColoredVertex> append_colored(std::vector<ColoredVertex> target, const std::vector<InkVertex>& vertices,
    Rgba rgba)
{
    target.reserve(target.size() + vertices.size());
    for (const InkVertex& vertex : vertices)
        target.push_back(colored(vertex, rgba));
    return target;
}

QSGMaterial* material_for(StrokeKind kind)
{
    if (kind == StrokeKind::Highlighter)
        return new DarkenMaterial;
    return new QSGVertexColorMaterial;
}

std::vector<ColoredVertex> placeholder_triangle()
{
    ColoredVertex vertex;
    vertex.set(placeholder_coordinate, placeholder_coordinate, 0, 0, 0, 0);
    return {vertex, vertex, vertex};
}

std::vector<InkVertex> placeholder_line()
{
    return {{placeholder_coordinate, placeholder_coordinate}, {placeholder_coordinate, placeholder_coordinate}};
}

std::unique_ptr<QSGGeometry> colored_geometry(const std::vector<ColoredVertex>& vertices)
{
    const std::vector<ColoredVertex> filled = vertices.empty() ? placeholder_triangle() : vertices;
    auto geometry = std::make_unique<QSGGeometry>(QSGGeometry::defaultAttributes_ColoredPoint2D(),
        static_cast<int>(filled.size()));
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    std::memcpy(geometry->vertexData(), filled.data(), filled.size() * sizeof(ColoredVertex));
    return geometry;
}

std::unique_ptr<QSGGeometry> line_geometry(const std::vector<InkVertex>& vertices)
{
    const std::vector<InkVertex> filled = vertices.empty() ? placeholder_line() : vertices;
    auto geometry = std::make_unique<QSGGeometry>(QSGGeometry::defaultAttributes_Point2D(),
        static_cast<int>(filled.size()));
    geometry->setDrawingMode(QSGGeometry::DrawLines);
    geometry->setLineWidth(1);
    std::memcpy(geometry->vertexData(), filled.data(), filled.size() * sizeof(InkVertex));
    return geometry;
}

void set_geometry_inplace(QSGGeometryNode* node, std::unique_ptr<QSGGeometry> geometry)
{
    node->setGeometry(geometry.release());
    node->markDirty(QSGNode::DirtyGeometry);
}

std::unique_ptr<QSGGeometry> stream_geometry(int capacity)
{
    auto geometry = std::make_unique<QSGGeometry>(QSGGeometry::defaultAttributes_ColoredPoint2D(), capacity);
    geometry->setDrawingMode(QSGGeometry::DrawTriangles);
    geometry->setVertexDataPattern(QSGGeometry::StreamPattern);
    std::memset(geometry->vertexData(), 0, static_cast<std::size_t>(capacity) * sizeof(ColoredVertex));
    return geometry;
}

void zero_vertices_inplace(QSGGeometryNode* node, int count)
{
    QSGGeometry* geometry = node->geometry();
    const int clamped = std::min(count, geometry->vertexCount());
    if (clamped <= 0)
        return;
    std::memset(geometry->vertexData(), 0, static_cast<std::size_t>(clamped) * sizeof(ColoredVertex));
    geometry->markVertexDataDirty();
    node->markDirty(QSGNode::DirtyGeometry);
}

QSGGeometryNode* live_node(StrokeKind kind)
{
    auto node = std::make_unique<QSGGeometryNode>();
    node->setGeometry(stream_geometry(live_min_capacity).release());
    node->setMaterial(material_for(kind));
    node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
    return node.release();
}

QSGGeometryNode* colored_node(StrokeKind kind)
{
    auto node = std::make_unique<QSGGeometryNode>();
    node->setGeometry(colored_geometry({}).release());
    node->setMaterial(material_for(kind));
    node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
    return node.release();
}

QSGGeometryNode* line_node(const std::vector<InkVertex>& vertices, const QColor& color)
{
    auto material = std::make_unique<QSGFlatColorMaterial>();
    material->setColor(color);
    auto node = std::make_unique<QSGGeometryNode>();
    node->setGeometry(line_geometry(vertices).release());
    node->setMaterial(material.release());
    node->setFlags(QSGNode::OwnsGeometry | QSGNode::OwnsMaterial);
    return node.release();
}

void set_line_color_inplace(QSGGeometryNode* node, const QColor& color)
{
    auto* material = static_cast<QSGFlatColorMaterial*>(node->material());
    if (material->color() == color)
        return;
    material->setColor(color);
    node->markDirty(QSGNode::DirtyMaterial);
}

QSGGeometryNode* appended_isolated(QSGNode* parent, QSGGeometryNode* node)
{
    auto* root = new QSGClipNode;
    root->setIsRectangular(true);
    root->setClipRect(QRectF(-1e6, -1e6, 2e6, 2e6));
    root->appendChildNode(node);
    parent->appendChildNode(root);
    return node;
}

ChunkVertices with_stroke(ChunkVertices result, const Stroke& stroke)
{
    const std::vector<InkVertex> vertices = tessellate_stroke(stroke);
    const Rgba rgba = rgba_of(stroke);
    if (stroke.kind == StrokeKind::Highlighter)
        result.highlight = append_colored(std::move(result.highlight), vertices, rgba);
    else if (stroke.kind == StrokeKind::Fill)
        result.fill = append_colored(std::move(result.fill), vertices, rgba);
    else
        result.pen = append_colored(std::move(result.pen), vertices, rgba);
    return result;
}

ChunkVertices chunk_vertices(const std::vector<Stroke>& strokes, const std::vector<int>& indices)
{
    ChunkVertices result;
    for (const int index : indices)
        result = with_stroke(std::move(result), strokes[static_cast<std::size_t>(index)]);
    return result;
}

ChunkSlot refilled(ChunkSlot slot, std::uint64_t key, const ChunkVertices& vertices)
{
    set_geometry_inplace(slot.highlight, colored_geometry(vertices.highlight));
    set_geometry_inplace(slot.fill, colored_geometry(vertices.fill));
    set_geometry_inplace(slot.pen, colored_geometry(vertices.pen));
    slot.key = key;
    return slot;
}

ChunkSlot cleared(ChunkSlot slot)
{
    if (slot.key == 0)
        return slot;
    return refilled(slot, 0, {});
}

ChunkSlot new_slot(const PageNodes& nodes)
{
    ChunkSlot slot;
    slot.highlight = appended_isolated(nodes.highlight_layer, colored_node(StrokeKind::Highlighter));
    slot.fill = appended_isolated(nodes.fill_layer, colored_node(StrokeKind::Fill));
    slot.pen = appended_isolated(nodes.pen_layer, colored_node(StrokeKind::Pen));
    return slot;
}

std::vector<ChunkSlot> synced_slots(const PageNodes& nodes, std::vector<ChunkSlot> chunk_slots,
    const std::vector<Stroke>& strokes, const std::vector<StrokeChunk>& chunks)
{
    std::size_t cursor = 0;
    for (const StrokeChunk& chunk : chunks) {
        const auto found = std::find_if(chunk_slots.begin() + static_cast<std::ptrdiff_t>(cursor), chunk_slots.end(),
            [&chunk](const ChunkSlot& slot) { return slot.key == chunk.key; });
        if (found != chunk_slots.end()) {
            const auto index = static_cast<std::size_t>(found - chunk_slots.begin());
            for (; cursor < index; ++cursor)
                chunk_slots[cursor] = cleared(chunk_slots[cursor]);
            ++cursor;
            continue;
        }
        if (cursor == chunk_slots.size())
            chunk_slots.push_back(new_slot(nodes));
        chunk_slots[cursor] = refilled(chunk_slots[cursor], chunk.key, chunk_vertices(strokes, chunk.indices));
        ++cursor;
    }
    for (; cursor < chunk_slots.size(); ++cursor)
        chunk_slots[cursor] = cleared(chunk_slots[cursor]);
    return chunk_slots;
}

std::size_t spare_count(const std::vector<ChunkSlot>& chunk_slots)
{
    const auto last_used = std::find_if(chunk_slots.rbegin(), chunk_slots.rend(), [](const ChunkSlot& slot) { return slot.key != 0; });
    return static_cast<std::size_t>(last_used - chunk_slots.rbegin());
}

std::vector<ChunkSlot> with_spares(const PageNodes& nodes, std::vector<ChunkSlot> chunk_slots)
{
    if (spare_count(chunk_slots) >= min_spare_slots)
        return chunk_slots;
    for (std::size_t i = 0; i < added_spare_slots; ++i)
        chunk_slots.push_back(new_slot(nodes));
    return chunk_slots;
}

std::vector<InkVertex> template_vertices(const Page& page)
{
    std::vector<InkVertex> vertices;
    if (page.pdf_index >= 0)
        return vertices;
    for (const QLineF& line : template_lines(page.page_template, QSizeF(page.width_pt, page.height_pt))) {
        vertices.push_back({static_cast<float>(line.x1()), static_cast<float>(line.y1())});
        vertices.push_back({static_cast<float>(line.x2()), static_cast<float>(line.y2())});
    }
    return vertices;
}

QSGNode* appended_node(QSGNode* parent)
{
    auto* node = new QSGNode;
    parent->appendChildNode(node);
    return node;
}

PageNodes make_page_nodes(QQuickWindow* window, const Page& page)
{
    PageNodes nodes;
    nodes.transform = new QSGTransformNode;
    QSGRectangleNode* background = window->createRectangleNode();
    background->setRect(QRectF(0, 0, page.width_pt, page.height_pt));
    background->setColor(Qt::white);
    nodes.transform->appendChildNode(background);
    nodes.image_slot = new QSGTransformNode;
    nodes.transform->appendChildNode(nodes.image_slot);
    const auto gray = static_cast<int>(template_line_gray * 255);
    nodes.transform->appendChildNode(line_node(template_vertices(page), QColor(gray, gray, gray)));
    nodes.image_layer = appended_node(nodes.transform);
    nodes.highlight_layer = appended_node(nodes.transform);
    nodes.live_highlight = appended_isolated(nodes.transform, live_node(StrokeKind::Highlighter));
    nodes.fill_layer = appended_node(nodes.transform);
    nodes.live_fill = appended_isolated(nodes.transform, live_node(StrokeKind::Fill));
    nodes.pen_layer = appended_node(nodes.transform);
    nodes.live_pen = appended_isolated(nodes.transform, live_node(StrokeKind::Pen));
    return nodes;
}

QMatrix4x4 page_matrix(const PageLayout& layout, int page, double zoom)
{
    QMatrix4x4 matrix;
    const QRectF& rect = layout.rects.at(static_cast<std::size_t>(page));
    matrix.translate(static_cast<float>(rect.x()), static_cast<float>(rect.y()));
    matrix.scale(static_cast<float>(zoom));
    return matrix;
}

QMatrix4x4 translation(QPointF offset)
{
    QMatrix4x4 matrix;
    matrix.translate(static_cast<float>(offset.x()), static_cast<float>(offset.y()));
    return matrix;
}

void set_matrix_inplace(QSGTransformNode* node, const QMatrix4x4& matrix)
{
    if (node->matrix() != matrix)
        node->setMatrix(matrix);
}

QQuickItem* input_item_at(QQuickItem* item, QPointF scene_point)
{
    if (!item->isVisible() || !item->isEnabled())
        return nullptr;
    const bool inside = item->contains(item->mapFromScene(scene_point));
    if (item->clip() && !inside)
        return nullptr;
    QList<QQuickItem*> children = item->childItems();
    std::stable_sort(children.begin(), children.end(),
        [](const QQuickItem* left, const QQuickItem* right) { return left->z() < right->z(); });
    for (auto child = children.rbegin(); child != children.rend(); ++child)
        if (QQuickItem* found = input_item_at(*child, scene_point))
            return found;
    if (inside && (item->acceptedMouseButtons() != Qt::NoButton || item->acceptTouchEvents()))
        return item;
    return nullptr;
}

bool is_real_mouse(const QMouseEvent* event)
{
    const auto type = event->device()->type();
    return type == QInputDevice::DeviceType::Mouse || type == QInputDevice::DeviceType::TouchPad;
}

double distance(QPointF first, QPointF second)
{
    return std::hypot(first.x() - second.x(), first.y() - second.y());
}

std::vector<std::uint64_t> merged_ids(std::vector<std::uint64_t> ids, const std::vector<std::uint64_t>& extra)
{
    for (const std::uint64_t id : extra)
        if (std::find(ids.begin(), ids.end(), id) == ids.end())
            ids.push_back(id);
    return ids;
}

std::vector<int> selected_indices(const std::vector<Stroke>& strokes, const std::vector<std::uint64_t>& ids)
{
    std::vector<int> indices;
    for (std::size_t i = 0; i < strokes.size(); ++i)
        if (std::find(ids.begin(), ids.end(), strokes[i].id) != ids.end())
            indices.push_back(static_cast<int>(i));
    return indices;
}

std::vector<QPointF> rect_corners(const QRectF& rect)
{
    return {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()};
}

QSGGeometryNode* live_target(const PageNodes& nodes, StrokeKind kind)
{
    if (kind == StrokeKind::Highlighter)
        return nodes.live_highlight;
    if (kind == StrokeKind::Fill)
        return nodes.live_fill;
    return nodes.live_pen;
}

std::vector<InkPoint> with_pressure(std::vector<InkPoint> points, float pressure)
{
    for (InkPoint& point : points)
        point.pressure = pressure;
    return points;
}

float mean_pressure(const std::vector<InkPoint>& points)
{
    if (points.empty())
        return 1.0f;
    float sum = 0;
    for (const InkPoint& point : points)
        sum += point.pressure;
    return sum / static_cast<float>(points.size());
}

std::vector<QPointF> lasso_outline(const LassoGesture& lasso)
{
    if (lasso.mode == LassoMode::Freeform || lasso.points.size() < 2)
        return lasso.points;
    return rect_corners(QRectF(lasso.points.front(), lasso.points.back()).normalized());
}

std::vector<ColoredVertex> with_disc(std::vector<ColoredVertex> target, QPointF center, double radius, Rgba rgba)
{
    const auto point_at = [&](int step) {
        const double angle = 2.0 * M_PI * step / handle_segments;
        return InkVertex {static_cast<float>(center.x() + radius * std::cos(angle)),
            static_cast<float>(center.y() + radius * std::sin(angle))};
    };
    const InkVertex middle {static_cast<float>(center.x()), static_cast<float>(center.y())};
    for (int i = 0; i < handle_segments; ++i) {
        target.push_back(colored(middle, rgba));
        target.push_back(colored(point_at(i), rgba));
        target.push_back(colored(point_at(i + 1), rgba));
    }
    return target;
}

std::vector<ColoredVertex> handle_vertices(const std::vector<Handle>& handles, double zoom, const QColor& accent)
{
    const Rgba halo {0, 0, 0, 70};
    const Rgba ring {255, 255, 255, 255};
    const Rgba core = pen_rgba(accent.rgba() | 0xff000000U);
    std::vector<ColoredVertex> vertices;
    for (const Handle& handle : handles) {
        vertices = with_disc(std::move(vertices), handle.page_point, handle_halo_px / zoom, halo);
        vertices = with_disc(std::move(vertices), handle.page_point, handle_ring_px / zoom, ring);
        vertices = with_disc(std::move(vertices), handle.page_point, handle_radius_px / zoom, core);
    }
    return vertices;
}

std::vector<Handle> handles_for(const std::vector<Stroke>& shown, std::size_t image_count, const QRectF& padded_bounds)
{
    std::vector<Handle> handles;
    if (image_count == 0 && shown.size() == 1 && shown.front().shape) {
        const std::vector<QPointF> points = shape_handles(*shown.front().shape);
        for (std::size_t i = 0; i < points.size(); ++i)
            handles.push_back({HandleKind::Shape, static_cast<int>(i), points[i]});
        return handles;
    }
    if (shown.empty() && image_count == 0)
        return handles;
    const std::vector<QPointF> corners = rect_corners(padded_bounds);
    for (std::size_t i = 0; i < corners.size(); ++i)
        handles.push_back({HandleKind::Corner, static_cast<int>(i), corners[i]});
    return handles;
}

double axis_scale(double anchor, double from, double to)
{
    const double span = from - anchor;
    if (std::abs(span) < 1e-6)
        return std::nan("");
    return (to - anchor) / span;
}

std::pair<double, double> resolved_scales(double scale_x, double scale_y, bool keep_aspect)
{
    const bool has_x = std::isfinite(scale_x);
    const bool has_y = std::isfinite(scale_y);
    const double x = has_x ? std::max(scale_x, min_scale) : 1.0;
    const double y = has_y ? std::max(scale_y, min_scale) : 1.0;
    if (!keep_aspect)
        return {x, y};
    const double uniform = has_x && has_y ? std::max(x, y) : (has_x ? x : y);
    return {uniform, uniform};
}

QTransform corner_transform(const QRectF& bounds, int corner, QPointF target, bool keep_aspect)
{
    const std::vector<QPointF> corners = rect_corners(bounds);
    const QPointF anchor = corners[static_cast<std::size_t>((corner + 2) % 4)];
    const QPointF from = corners[static_cast<std::size_t>(corner)];
    const auto [scale_x, scale_y] = resolved_scales(axis_scale(anchor.x(), from.x(), target.x()),
        axis_scale(anchor.y(), from.y(), target.y()), keep_aspect);
    QTransform transform;
    transform.translate(anchor.x(), anchor.y());
    transform.scale(scale_x, scale_y);
    transform.translate(-anchor.x(), -anchor.y());
    return transform;
}

std::vector<Stroke> transformed(std::vector<Stroke> strokes, const QTransform& transform)
{
    for (Stroke& stroke : strokes)
        stroke = transform_stroke(std::move(stroke), transform);
    return strokes;
}

std::vector<PageImage> transformed_images(std::vector<PageImage> images, const QTransform& transform)
{
    for (PageImage& image : images)
        image.rect_pt = transform.mapRect(image.rect_pt).normalized();
    return images;
}

Stroke reshaped(Stroke stroke, int anchor_index, QPointF target)
{
    const float pressure = mean_pressure(stroke.points);
    stroke.shape = move_shape_anchor(*stroke.shape, anchor_index, target);
    stroke.points = shape_points(*stroke.shape, pressure);
    return stroke;
}

std::optional<std::uint64_t> stroke_at(const std::vector<Stroke>& strokes, QPointF point, double radius)
{
    for (const bool fills : {false, true})
        for (auto stroke = strokes.rbegin(); stroke != strokes.rend(); ++stroke)
            if ((stroke->kind == StrokeKind::Fill) == fills && stroke_hit_by_segment(*stroke, point, point, radius))
                return stroke->id;
    return std::nullopt;
}

bool contains_id(const std::vector<std::uint64_t>& ids, std::uint64_t id)
{
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

double percentile(std::vector<double> values, double fraction)
{
    if (values.empty())
        return 0;
    std::sort(values.begin(), values.end());
    const auto index = static_cast<std::size_t>(fraction * static_cast<double>(values.size() - 1));
    return values[index];
}

double mean(const std::vector<double>& values)
{
    if (values.empty())
        return 0;
    double sum = 0;
    for (const double value : values)
        sum += value;
    return sum / static_cast<double>(values.size());
}

}

class CanvasNode : public QSGTransformNode {
public:
    CanvasNode()
    {
        pages_layer = appended_node(this);
        overlay = new QSGTransformNode;
        appendChildNode(overlay);
        selection_shift = new QSGTransformNode;
        overlay->appendChildNode(selection_shift);
        selection_images = appended_node(selection_shift);
        selection_highlight = appended_isolated(selection_shift, colored_node(StrokeKind::Highlighter));
        selection_fill = appended_isolated(selection_shift, colored_node(StrokeKind::Fill));
        selection_pen = appended_isolated(selection_shift, colored_node(StrokeKind::Pen));
        selection_frame = appended_isolated(selection_shift, line_node({}, Qt::blue));
        selection_handles = appended_isolated(selection_shift, colored_node(StrokeKind::Pen));
        lasso = appended_isolated(overlay, line_node({}, Qt::blue));
        laser = new LaserNode;
        appended_isolated(this, laser);
    }

    QSGNode* pages_layer = nullptr;
    QSGTransformNode* overlay = nullptr;
    QSGTransformNode* selection_shift = nullptr;
    QSGNode* selection_images = nullptr;
    ImageTextures image_textures;
    std::vector<std::uint64_t> overlay_image_ids;
    QSGGeometryNode* selection_highlight = nullptr;
    QSGGeometryNode* selection_fill = nullptr;
    QSGGeometryNode* selection_pen = nullptr;
    QSGGeometryNode* selection_frame = nullptr;
    QSGGeometryNode* selection_handles = nullptr;
    QSGGeometryNode* lasso = nullptr;
    LaserNode* laser = nullptr;
    std::map<int, PageNodes> pages;
    int live_page = -1;
    QSGGeometryNode* live = nullptr;
    std::uint64_t live_generation = 0;
    int live_uploaded = 0;
    int live_written = 0;
    std::uint64_t overlay_generation = 0;
};

InkCanvas::InkCanvas(QQuickItem* parent)
    : QQuickItem(parent)
    , m_renderer(std::make_unique<PageRenderer>())
{
    setFlag(ItemHasContents);
    setAcceptedMouseButtons(Qt::LeftButton);
    setAcceptTouchEvents(true);
    setAcceptHoverEvents(true);
    setFlag(ItemAcceptsDrops);
    m_clock.start();
    m_latency.enabled = qEnvironmentVariableIntValue("QUILL_LATENCY") == 1;
    m_latency.clock.start();
    m_flick_timer.setInterval(8);
    m_flick_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_flick_timer, &QTimer::timeout, this, &InkCanvas::flick_step_inplace);
    m_idle_timer.setSingleShot(true);
    m_idle_timer.setInterval(static_cast<int>(idle_after_ms) + 50);
    connect(&m_idle_timer, &QTimer::timeout, this, [this] { update(); });
    m_settle_timer.setSingleShot(true);
    m_settle_timer.setInterval(150);
    connect(&m_settle_timer, &QTimer::timeout, this, &InkCanvas::request_rasters_inplace);
    m_hold_timer.setSingleShot(true);
    m_hold_timer.setInterval(hold_ms);
    connect(&m_hold_timer, &QTimer::timeout, this, &InkCanvas::hold_elapsed_inplace);
    m_flash_timer.setSingleShot(true);
    m_flash_timer.setInterval(flash_ms);
    connect(&m_flash_timer, &QTimer::timeout, this, &InkCanvas::flash_done_inplace);
    m_laser_timer.setSingleShot(true);
    m_laser_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_laser_timer, &QTimer::timeout, this, &InkCanvas::laser_tick_inplace);
    connect(m_renderer.get(), &PageRenderer::rendered, this, &InkCanvas::raster_ready_inplace);
    m_repaint_timer.setSingleShot(true);
    connect(&m_repaint_timer, &QTimer::timeout, this, &InkCanvas::repaint_inplace);
    overlay_attach_inplace();
    attach_window_inplace(window());
}

InkCanvas::~InkCanvas()
{
    if (m_window) {
        m_window->removeEventFilter(this);
        disconnect(m_window, nullptr, this, nullptr);
    }
    if (overlay_owned()) {
        m_overlay.overlay->set_mode(OverlayMode::Closed);
        m_overlay.overlay->set_owner(nullptr);
    }
}

DocumentStore* InkCanvas::store() const
{
    return m_store;
}

void InkCanvas::set_store(DocumentStore* store)
{
    if (m_store == store)
        return;
    overlay_recover_inplace();
    m_overlay.unconfirmed.clear();
    if (m_store)
        disconnect(m_store, nullptr, this, nullptr);
    m_store = store;
    if (m_store) {
        connect(m_store, &DocumentStore::documentReset, this, &InkCanvas::document_reset_inplace);
        connect(m_store, &DocumentStore::pagesChanged, this, &InkCanvas::pages_changed_inplace);
        connect(m_store, &DocumentStore::pageChanged, this, &InkCanvas::page_changed_inplace);
        m_store->set_edit_probe_inplace([canvas = QPointer<InkCanvas>(this)] { return canvas && canvas->pointer_active(); });
    }
    emit storeChanged();
    document_reset_inplace();
}

int InkCanvas::tool() const
{
    return static_cast<int>(m_tool);
}

void InkCanvas::set_tool(int tool)
{
    const auto next = static_cast<Tool>(std::clamp(tool, 0, static_cast<int>(Tool::Laser)));
    if (next == m_tool)
        return;
    overlay_recover_inplace();
    m_tool = next;
    if (m_tool != Tool::Lasso)
        clearSelection();
    overlay_refresh_inplace();
    overlay_event_inplace(OverlayEvent::ContentChanged);
    emit toolChanged();
}

QColor InkCanvas::color() const
{
    return m_color;
}

void InkCanvas::set_color(const QColor& color)
{
    if (color == m_color)
        return;
    overlay_recover_inplace();
    m_color = color;
    overlay_event_inplace(OverlayEvent::ContentChanged);
    emit colorChanged();
}

qreal InkCanvas::pen_width() const
{
    return m_pen_width;
}

void InkCanvas::set_pen_width(qreal width)
{
    if (qFuzzyCompare(width, m_pen_width) || width <= 0)
        return;
    overlay_recover_inplace();
    m_pen_width = width;
    overlay_event_inplace(OverlayEvent::ContentChanged);
    emit penWidthChanged();
}

qreal InkCanvas::zoom() const
{
    return m_zoom;
}

void InkCanvas::set_zoom(qreal zoom)
{
    if (zoom <= 0)
        return;
    zoomBy(zoom / m_zoom, QPointF(width() / 2.0, height() / 2.0));
}

qreal InkCanvas::content_y() const
{
    return m_origin.y();
}

void InkCanvas::set_content_y(qreal content_y)
{
    set_view_inplace(m_zoom, QPointF(m_origin.x(), content_y));
}

qreal InkCanvas::content_x() const
{
    return m_origin.x();
}

void InkCanvas::set_content_x(qreal content_x)
{
    set_view_inplace(m_zoom, QPointF(content_x, m_origin.y()));
}

qreal InkCanvas::content_height() const
{
    return m_layout.content_size.height();
}

int InkCanvas::current_page() const
{
    return m_current_page;
}

bool InkCanvas::has_selection() const
{
    return m_selection.page >= 0;
}

QRectF InkCanvas::selection_rect() const
{
    return m_selection_rect;
}

int InkCanvas::lasso_mode() const
{
    return static_cast<int>(m_lasso_mode);
}

void InkCanvas::set_lasso_mode(int mode)
{
    const auto next = static_cast<LassoMode>(std::clamp(mode, 0, static_cast<int>(LassoMode::Rectangle)));
    if (next == m_lasso_mode)
        return;
    m_lasso_mode = next;
    emit lassoModeChanged();
}

QColor InkCanvas::accent_color() const
{
    return m_accent;
}

void InkCanvas::set_accent_color(const QColor& color)
{
    if (color == m_accent)
        return;
    m_accent = color;
    ++m_overlay_generation;
    overlay_event_inplace(OverlayEvent::ContentChanged);
    emit accentColorChanged();
    update();
}

bool InkCanvas::keep_aspect() const
{
    return m_keep_aspect;
}

void InkCanvas::set_keep_aspect(bool keep_aspect)
{
    if (keep_aspect == m_keep_aspect)
        return;
    m_keep_aspect = keep_aspect;
    emit keepAspectChanged();
}

bool InkCanvas::pen_locks_aspect() const
{
    return m_pen_locks_aspect;
}

void InkCanvas::set_pen_locks_aspect(bool locks)
{
    if (locks == m_pen_locks_aspect)
        return;
    m_pen_locks_aspect = locks;
    emit penLocksAspectChanged();
}

bool InkCanvas::eink() const
{
    return m_eink;
}

void InkCanvas::set_eink(bool eink)
{
    if (eink == m_eink)
        return;
    m_eink = eink;
    m_flick_timer.stop();
    m_idle_timer.stop();
    m_render_reset = true;
    m_rasters.clear();
    relayout_inplace();
    set_view_inplace(m_zoom, m_origin);
    emit einkChanged();
}

const PageLayout& InkCanvas::page_layout() const
{
    return m_layout;
}

QPointF InkCanvas::item_to_page(int page, QPointF item_point) const
{
    return content_to_page(m_layout, page, m_zoom, item_point + m_origin);
}

void InkCanvas::scrollToPage(int page)
{
    if (page < 0 || page >= static_cast<int>(m_layout.rects.size()))
        return;
    set_view_inplace(m_zoom, QPointF(m_origin.x(), m_layout.rects[static_cast<std::size_t>(page)].top() - page_gap));
}

void InkCanvas::deleteSelection()
{
    if (!m_store || m_selection.page < 0)
        return;
    const Selection selection = m_selection;
    clearSelection();
    m_store->remove_strokes_inplace(selection.page, selection.ids);
}

void InkCanvas::duplicateSelection()
{
    if (!m_store || m_selection.page < 0 || m_selection.dragging)
        return;
    const int page = m_selection.page;
    const std::vector<std::uint64_t> ids = m_store->duplicate_strokes_inplace(page, m_selection.ids,
        QPointF(duplicate_offset_pt, duplicate_offset_pt));
    if (ids.empty())
        return;
    set_selection_inplace(selection_of(page, ids));
}

void InkCanvas::clearSelection()
{
    m_handle = {};
    set_selection_inplace({});
}

void InkCanvas::fitWidth()
{
    const double fit = fit_width_zoom(page_sizes(), width());
    zoomBy(fit / m_zoom, QPointF(width() / 2.0, 0));
    m_fit_mode = true;
}

void InkCanvas::zoomBy(qreal factor, QPointF anchor)
{
    if (!std::isfinite(factor) || factor <= 0)
        return;
    m_fit_mode = false;
    const double next_zoom = std::clamp(m_zoom * factor, min_zoom, max_zoom);
    const QPointF content_point = anchor + m_origin;
    const int page = page_nearest(m_layout, content_point.y());
    if (page < 0) {
        set_view_inplace(next_zoom, m_origin);
        return;
    }
    const QPointF page_point = content_to_page(m_layout, page, m_zoom, content_point);
    const PageLayout next_layout = layout_pages(page_sizes(), next_zoom, width());
    set_view_inplace(next_zoom, page_to_content(next_layout, page, next_zoom, page_point) - anchor);
}

void InkCanvas::geometryChange(const QRectF& new_geometry, const QRectF& old_geometry)
{
    QQuickItem::geometryChange(new_geometry, old_geometry);
    if (new_geometry.size() == old_geometry.size())
        return;
    if (m_fit_mode && new_geometry.width() > 0) {
        fitWidth();
        return;
    }
    relayout_inplace();
    set_view_inplace(m_zoom, m_origin);
}

void InkCanvas::itemChange(ItemChange change, const ItemChangeData& value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemSceneChange)
        attach_window_inplace(value.window);
    if (change == ItemVisibleHasChanged)
        visibility_changed_inplace(value.boolValue);
}

void InkCanvas::visibility_changed_inplace(bool visible)
{
    overlay_recover_inplace();
    if (m_window && visible)
        m_window->installEventFilter(this);
    if (m_window && !visible)
        m_window->removeEventFilter(this);
    overlay_refresh_inplace();
    update();
    if (visible) {
        request_rasters_inplace();
        return;
    }
    if (m_tablet_drawing) {
        m_tablet_drawing = false;
        pointer_release_inplace();
        gesture_end_inplace();
    }
    m_renderer->cancel_all();
    m_rasters.clear();
}

void InkCanvas::attach_window_inplace(QQuickWindow* window)
{
    if (window == m_window)
        return;
    if (m_window) {
        m_window->removeEventFilter(this);
        disconnect(m_window, nullptr, this, nullptr);
    }
    m_window = window;
    m_render_reset = true;
    m_rasters.clear();
    if (!m_window) {
        overlay_refresh_inplace();
        return;
    }
    if (isVisible())
        m_window->installEventFilter(this);
    if (m_latency.enabled)
        connect(m_window, &QQuickWindow::frameSwapped, this, &InkCanvas::frame_swapped_inplace, Qt::DirectConnection);
    if (!m_overlay.overlay)
        return;
    connect(m_window, &QQuickWindow::afterAnimating, this, &InkCanvas::overlay_region_changed_inplace);
    connect(m_window, &QQuickWindow::frameSwapped, this, &InkCanvas::overlay_frame_swapped_inplace, Qt::DirectConnection);
}

void InkCanvas::releaseResources()
{
    m_render_reset = true;
    m_rasters.clear();
}

bool InkCanvas::eventFilter(QObject* watched, QEvent* event)
{
    if (watched != m_window)
        return QQuickItem::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::TabletPress:
    case QEvent::TabletMove:
    case QEvent::TabletRelease:
        return handle_tablet(static_cast<QTabletEvent*>(event));
    default:
        return QQuickItem::eventFilter(watched, event);
    }
}

bool InkCanvas::handle_tablet(QTabletEvent* event)
{
    m_last_tablet_ms = m_clock.elapsed();
    if (overlay_swallows_inplace(*event)) {
        event->accept();
        return true;
    }
    const QPointF item_point = mapFromScene(event->scenePosition());
    const auto pressure = static_cast<float>(event->pressure());
    if (event->type() == QEvent::TabletPress) {
        const bool side_button = event->button() != Qt::LeftButton;
        if ((side_button && !m_eink) || pointer_active() || !accepts_pen_at(event->scenePosition()))
            return false;
        const bool eraser = side_button || event->pointerType() == QPointingDevice::PointerType::Eraser;
        m_tablet_drawing = true;
        m_modifiers = event->modifiers();
        mark_input_inplace(static_cast<qint64>(event->timestamp()));
        pointer_press_inplace(item_point, pressure, eraser ? PointerRole::Erase : PointerRole::Draw);
        gesture_start_inplace();
        event->accept();
        return true;
    }
    if (!m_tablet_drawing)
        return false;
    mark_input_inplace(static_cast<qint64>(event->timestamp()));
    m_modifiers = event->modifiers();
    if (event->type() == QEvent::TabletMove) {
        pointer_move_inplace(item_point, pressure);
        event->accept();
        return true;
    }
    m_tablet_drawing = false;
    pointer_release_inplace();
    gesture_end_inplace();
    event->accept();
    return true;
}

bool InkCanvas::accepts_pen_at(QPointF scene_point) const
{
    if (!m_window || !isVisible() || !isEnabled())
        return false;
    return input_item_at(m_window->contentItem(), scene_point) == this;
}

bool InkCanvas::pen_near() const
{
    return m_tablet_drawing || m_clock.elapsed() - m_last_tablet_ms < pen_near_ms;
}

void InkCanvas::mousePressEvent(QMouseEvent* event)
{
    if (!is_real_mouse(event) || event->button() != Qt::LeftButton || pointer_active() || pen_near()) {
        event->ignore();
        return;
    }
    m_mouse_drawing = true;
    m_modifiers = event->modifiers();
    mark_input_inplace(static_cast<qint64>(event->timestamp()));
    pointer_press_inplace(event->position(), 1.0f, PointerRole::Draw);
    gesture_start_inplace();
    event->accept();
}

void InkCanvas::mouseMoveEvent(QMouseEvent* event)
{
    if (!m_mouse_drawing) {
        event->ignore();
        return;
    }
    mark_input_inplace(static_cast<qint64>(event->timestamp()));
    m_modifiers = event->modifiers();
    pointer_move_inplace(event->position(), 1.0f);
    event->accept();
}

void InkCanvas::mouseReleaseEvent(QMouseEvent* event)
{
    if (!m_mouse_drawing) {
        event->ignore();
        return;
    }
    m_mouse_drawing = false;
    mark_input_inplace(static_cast<qint64>(event->timestamp()));
    pointer_release_inplace();
    gesture_end_inplace();
    event->accept();
}

void InkCanvas::mouseUngrabEvent()
{
    if (!m_mouse_drawing)
        return;
    m_mouse_drawing = false;
    pointer_release_inplace();
    gesture_end_inplace();
}

void InkCanvas::wheelEvent(QWheelEvent* event)
{
    m_flick_timer.stop();
    const QPoint angle = event->angleDelta();
    if (event->modifiers() & Qt::ControlModifier) {
        zoomBy(std::pow(1.0015, angle.y()), event->position());
        event->accept();
        return;
    }
    const QPointF pixels = event->pixelDelta().isNull() ? QPointF(angle) * 0.5 : QPointF(event->pixelDelta());
    scroll_by_inplace(-pixels);
    event->accept();
}

void InkCanvas::mark_input_inplace(qint64 event_ms)
{
    repaint_inplace();
    m_last_input_ms = m_clock.elapsed();
    if (!m_eink)
        m_idle_timer.start();
    if (m_latency.enabled)
        m_latency.pending.push_back({m_latency.clock.nsecsElapsed(), event_ms});
}

bool InkCanvas::pointer_active() const
{
    return m_live.active || m_erase.active || m_lasso.active || m_selection.dragging || m_handle.active
        || m_laser.drawing;
}

void InkCanvas::pointer_press_inplace(QPointF item_point, float pressure, PointerRole role)
{
    m_flick_timer.stop();
    touch_drop_inplace();
    m_role = role;
    m_pointer_point = item_point;
    const int page = page_for_point(item_point);
    if (role == PointerRole::Erase || m_tool == Tool::Eraser) {
        erase_begin_inplace(page, page >= 0 ? item_to_page(page, item_point) : QPointF());
        return;
    }
    if (m_tool == Tool::Laser) {
        laser_press_inplace(item_point);
        return;
    }
    if (const std::optional<Handle> handle = handle_at(item_point)) {
        handle_begin_inplace(*handle, item_to_page(m_selection.page, item_point));
        return;
    }
    if (page < 0)
        return;
    const QPointF page_point = item_to_page(page, item_point);
    if (m_tool != Tool::Lasso) {
        stroke_begin_inplace(page, page_point, pressure);
        m_live.hold_anchor = item_point;
        m_hold_timer.start();
        return;
    }
    if (m_selection.page == page && m_selection.bounds.contains(page_point)) {
        m_selection.dragging = true;
        m_selection.drag_start = page_point;
        return;
    }
    lasso_begin_inplace(page, page_point);
}

void InkCanvas::pointer_move_inplace(QPointF item_point, float pressure)
{
    m_pointer_point = item_point;
    if (m_live.active) {
        stroke_extend_inplace(item_to_page(m_live.page, item_point), pressure);
        hold_track_inplace(item_point);
    }
    if (m_erase.active)
        erase_extend_inplace(item_point);
    if (m_lasso.active)
        lasso_extend_inplace(item_to_page(m_lasso.page, item_point));
    if (m_selection.dragging)
        drag_extend_inplace(item_to_page(m_selection.page, item_point));
    if (m_handle.active)
        handle_extend_inplace(item_to_page(m_selection.page, item_point));
    if (m_laser.drawing)
        m_laser = laser_moved(std::move(m_laser), item_point + m_origin);
}

void InkCanvas::pointer_release_inplace()
{
    if (m_live.active)
        stroke_commit_inplace();
    if (m_erase.active)
        erase_commit_inplace();
    if (m_lasso.active)
        lasso_commit_inplace();
    if (m_selection.dragging)
        drag_commit_inplace();
    if (m_handle.active)
        handle_commit_inplace();
    if (m_laser.drawing)
        laser_release_inplace();
}

QColor InkCanvas::ink_color() const
{
    QColor color = m_color;
    if (m_tool == Tool::Highlighter && color.alpha() == 255)
        color.setAlpha(highlighter_alpha);
    return color;
}

void InkCanvas::stroke_begin_inplace(int page, QPointF page_point, float pressure)
{
    const std::uint64_t generation = m_live.generation + 1;
    m_live = {};
    m_live.generation = generation;
    m_live.active = true;
    m_live.page = page;
    const bool highlighter = m_tool == Tool::Highlighter;
    m_live.stroke.kind = highlighter ? StrokeKind::Highlighter : StrokeKind::Pen;
    m_live.stroke.argb = ink_color().rgba();
    m_live.stroke.width = static_cast<float>(m_pen_width);
    m_live.style = style_of(m_live.stroke);
    const InkPoint point {static_cast<float>(page_point.x()), static_cast<float>(page_point.y()), pen_pressure(pressure)};
    const TessStep step = tessellate_append({}, point, m_live.style);
    m_live.tail = step.tail;
    m_live.vertices = step.vertices;
    m_live.stroke.points.push_back(point);
}

void InkCanvas::stroke_extend_inplace(QPointF page_point, float pressure)
{
    if (m_live.mode != LiveMode::Ink)
        return;
    const float previous = m_live.stroke.points.back().pressure;
    const InkPoint point {static_cast<float>(page_point.x()), static_cast<float>(page_point.y()),
        smooth_pressure(previous, pen_pressure(pressure))};
    TessStep step = tessellate_append(m_live.tail, point, m_live.style);
    if (step.tail.count == m_live.tail.count)
        return;
    m_live.tail = step.tail;
    m_live.vertices.insert(m_live.vertices.end(), step.vertices.begin(), step.vertices.end());
    m_live.cap = tessellate_cap(m_live.tail, m_live.style);
    m_live.stroke.points.push_back(point);
}

void InkCanvas::stroke_commit_inplace()
{
    m_hold_timer.stop();
    m_flash_timer.stop();
    m_live.flash = false;
    m_live.mode = LiveMode::Ink;
    m_live.active = false;
    if (m_store && !m_live.stroke.points.empty())
        m_store->add_stroke_inplace(m_live.page, std::move(m_live.stroke));
    m_live.stroke = {};
    m_live.vertices.clear();
    m_live.cap.clear();
    update_when_quiet_inplace();
}

void InkCanvas::hold_track_inplace(QPointF item_point)
{
    if (m_live.mode != LiveMode::Ink || distance(item_point, m_live.hold_anchor) <= hold_slop_px)
        return;
    m_live.hold_anchor = item_point;
    m_hold_timer.start();
}

void InkCanvas::hold_elapsed_inplace()
{
    if (!m_live.active || m_live.mode != LiveMode::Ink || m_live.stroke.points.size() < 3 || !m_store)
        return;
    const std::vector<InkPoint>& points = m_live.stroke.points;
    const std::vector<Stroke>& strokes = m_store->document().pages[static_cast<std::size_t>(m_live.page)].strokes;
    if (is_scribble(points)) {
        std::optional<std::vector<InkPoint>> region = scribble_fill_region(strokes, points);
        if (!region)
            return;
        Stroke fill = m_live.stroke;
        fill.kind = StrokeKind::Fill;
        fill.argb = fill_argb(m_color, m_live.stroke.kind == StrokeKind::Highlighter);
        fill.points = with_pressure(std::move(*region), 1.0f);
        fill.shape = region_shape(strokes, fill.points);
        snap_live_inplace(LiveMode::Fill, std::move(fill));
        return;
    }
    const std::optional<RecognizedShape> shape = recognize_shape(points);
    if (!shape)
        return;
    Stroke stroke = m_live.stroke;
    stroke.shape = snap_shape_to_strokes(shape->geometry, strokes, static_cast<float>(shape_snap_px / m_zoom));
    stroke.points = shape_points(*stroke.shape, mean_pressure(points));
    snap_live_inplace(LiveMode::Shape, std::move(stroke));
}

void InkCanvas::snap_live_inplace(LiveMode mode, Stroke stroke)
{
    std::vector<InkVertex> vertices = tessellate_stroke(stroke);
    if (vertices.empty())
        return;
    m_live.stroke = std::move(stroke);
    m_live.style = style_of(m_live.stroke);
    m_live.vertices = std::move(vertices);
    m_live.cap.clear();
    m_live.mode = mode;
    m_live.flash = true;
    ++m_live.generation;
    m_flash_timer.start();
    overlay_event_inplace(OverlayEvent::LiveStart);
    update();
}

void InkCanvas::flash_done_inplace()
{
    if (!m_live.active || !m_live.flash)
        return;
    m_live.flash = false;
    ++m_live.generation;
    update();
}

void InkCanvas::erase_begin_inplace(int page, QPointF page_point)
{
    m_erase = {};
    m_erase.active = true;
    m_erase.page = -1;
    if (page >= 0)
        erase_extend_inplace(page_to_content(m_layout, page, m_zoom, page_point) - m_origin);
}

void InkCanvas::erase_extend_inplace(QPointF item_point)
{
    const int page = page_for_point(item_point);
    if (page < 0 || !m_store) {
        m_erase.page = -1;
        return;
    }
    const QPointF point = item_to_page(page, item_point);
    const std::vector<Stroke>& strokes = m_store->document().pages[static_cast<std::size_t>(page)].strokes;
    if (page != m_erase.page) {
        m_erase.page = page;
        m_erase.last_page_point = point;
        m_erase.bounds.clear();
        for (const Stroke& stroke : strokes)
            m_erase.bounds.emplace_back(stroke.id, stroke_bounds(stroke));
    }
    const double radius = eraser_radius_px / m_zoom;
    const QRectF reach = QRectF(m_erase.last_page_point, point).normalized().adjusted(-radius, -radius, radius, radius);
    std::vector<std::uint64_t>& hits = m_erase.hits[page];
    const std::size_t before = hits.size();
    for (std::size_t i = 0; i < m_erase.bounds.size() && i < strokes.size(); ++i) {
        const auto& [id, bounds] = m_erase.bounds[i];
        if (!bounds.intersects(reach) || strokes[i].id != id || std::find(hits.begin(), hits.end(), id) != hits.end())
            continue;
        if (stroke_hit_by_segment(strokes[i], m_erase.last_page_point, point, radius))
            hits.push_back(id);
    }
    m_erase.last_page_point = point;
    if (hits.size() != before)
        m_dirty_pages.insert(page);
}

void InkCanvas::erase_commit_inplace()
{
    const auto hits = std::move(m_erase.hits);
    m_erase = {};
    for (const auto& [page, ids] : hits) {
        m_dirty_pages.insert(page);
        if (m_store && !ids.empty())
            m_store->remove_strokes_inplace(page, ids);
    }
    update();
}

void InkCanvas::lasso_begin_inplace(int page, QPointF page_point)
{
    clearSelection();
    m_lasso = {true, page, m_lasso_mode, {page_point}};
    ++m_overlay_generation;
}

void InkCanvas::lasso_extend_inplace(QPointF page_point)
{
    m_lasso.reach = std::max(m_lasso.reach, distance(page_point, m_lasso.points.front()));
    if (m_lasso.mode == LassoMode::Rectangle) {
        m_lasso.points = {m_lasso.points.front(), page_point};
        ++m_overlay_generation;
        return;
    }
    if (distance(page_point, m_lasso.points.back()) * m_zoom < 1.5)
        return;
    m_lasso.points.push_back(page_point);
    ++m_overlay_generation;
}

void InkCanvas::lasso_commit_inplace()
{
    const LassoGesture lasso = std::move(m_lasso);
    m_lasso = {};
    ++m_overlay_generation;
    update();
    if (lasso.reach * m_zoom <= tap_slop_px) {
        tap_select_inplace(lasso.page, lasso.points.front(), false);
        return;
    }
    const std::size_t needed = lasso.mode == LassoMode::Rectangle ? 2 : 3;
    if (!m_store || lasso.points.size() < needed)
        return;
    const Page& model = m_store->document().pages[static_cast<std::size_t>(lasso.page)];
    const std::vector<QPointF> outline = lasso_outline(lasso);
    const QPolygonF polygon(QList<QPointF>(outline.begin(), outline.end()));
    const std::vector<std::uint64_t> ids = lasso.mode == LassoMode::Rectangle
        ? strokes_in_rect(model.strokes, QRectF(lasso.points.front(), lasso.points.back()).normalized(), 0.5)
        : strokes_in_lasso(model.strokes, polygon);
    const Selection selection = selection_of(lasso.page, merged_ids(ids, images_in_polygon(model.images, polygon)));
    if (selection.page >= 0)
        set_selection_inplace(selection);
}

void InkCanvas::drag_extend_inplace(QPointF page_point)
{
    m_selection.offset = page_point - m_selection.drag_start;
    refresh_selection_rect_inplace();
}

void InkCanvas::drag_commit_inplace()
{
    const QPointF offset = m_selection.offset;
    m_selection.dragging = false;
    m_selection.offset = QPointF();
    ++m_overlay_generation;
    update();
    if (distance(offset, QPointF()) * m_zoom <= tap_slop_px) {
        refresh_selection_rect_inplace();
        tap_select_inplace(m_selection.page, m_selection.drag_start, true);
        return;
    }
    m_selection.bounds.translate(offset);
    if (m_store)
        m_store->move_strokes_inplace(m_selection.page, m_selection.ids, offset);
    refresh_selection_rect_inplace();
}

void InkCanvas::tap_select_inplace(int page, QPointF page_point, bool keep_when_missed)
{
    if (!m_store || page < 0)
        return;
    const Page& model = m_store->document().pages[static_cast<std::size_t>(page)];
    std::optional<std::uint64_t> hit = stroke_at(model.strokes, page_point, tap_radius_px / m_zoom);
    if (!hit)
        hit = image_at(model.images, page_point);
    if (!hit) {
        if (!keep_when_missed)
            clearSelection();
        return;
    }
    if (keep_when_missed && contains_id(m_selection.ids, *hit))
        return;
    set_selection_inplace(selection_of(page, {*hit}));
}

std::vector<Stroke> InkCanvas::shown_selection() const
{
    if (m_handle.active)
        return m_handle.preview;
    std::vector<Stroke> shown;
    if (!m_store || m_selection.page < 0)
        return shown;
    const std::vector<Stroke>& strokes = m_store->document().pages[static_cast<std::size_t>(m_selection.page)].strokes;
    for (const int index : selected_indices(strokes, m_selection.ids))
        shown.push_back(strokes[static_cast<std::size_t>(index)]);
    return shown;
}

std::vector<PageImage> InkCanvas::shown_images() const
{
    if (m_handle.active)
        return m_handle.image_preview;
    if (!m_store || m_selection.page < 0)
        return {};
    return images_with(m_store->document().pages[static_cast<std::size_t>(m_selection.page)].images, m_selection.ids);
}

QRectF InkCanvas::shown_bounds() const
{
    if (!m_handle.active)
        return m_selection.bounds;
    return selection_bounds(m_handle.preview, m_selection.ids).united(images_bounds(m_handle.image_preview, m_selection.ids));
}

std::vector<Handle> InkCanvas::selection_handles() const
{
    const std::vector<Stroke> shown = shown_selection();
    const double pad = selection_pad_px / m_zoom;
    return handles_for(shown, shown_images().size(), shown_bounds().adjusted(-pad, -pad, pad, pad));
}

std::optional<Handle> InkCanvas::handle_at(QPointF item_point) const
{
    const int page = m_selection.page;
    if (m_tool != Tool::Lasso || m_role != PointerRole::Draw || page < 0 || page >= static_cast<int>(m_layout.rects.size()))
        return std::nullopt;
    std::optional<Handle> nearest;
    double best = handle_hit_px;
    for (const Handle& handle : selection_handles()) {
        const QPointF handle_item = page_to_content(m_layout, page, m_zoom, handle.page_point) - m_origin;
        const double gap = distance(handle_item, item_point);
        if (gap > best)
            continue;
        best = gap;
        nearest = handle;
    }
    return nearest;
}

void InkCanvas::handle_begin_inplace(const Handle& handle, QPointF page_point)
{
    if (!m_store)
        return;
    HandleDrag drag;
    drag.active = true;
    drag.handle = handle;
    drag.press_point = page_point;
    drag.originals = shown_selection();
    drag.preview = drag.originals;
    drag.image_originals = shown_images();
    drag.image_preview = drag.image_originals;
    drag.keep_aspect = m_keep_aspect || (m_tablet_drawing && m_pen_locks_aspect) || !drag.image_originals.empty();
    drag.start_bounds = m_selection.bounds;
    m_handle = std::move(drag);
}

void InkCanvas::handle_extend_inplace(QPointF page_point)
{
    const QPointF delta = page_point - m_handle.press_point;
    m_handle.moved = m_handle.moved || !delta.isNull();
    if (m_handle.handle.kind == HandleKind::Shape && m_handle.originals.size() == 1 && m_handle.image_originals.empty()) {
        m_handle.preview = {reshaped(m_handle.originals.front(), m_handle.handle.index, m_handle.handle.page_point + delta)};
    } else {
        const int corner = m_handle.handle.index;
        const QPointF target = rect_corners(m_handle.start_bounds)[static_cast<std::size_t>(corner)] + delta;
        const bool keep_aspect = m_handle.keep_aspect || m_modifiers.testFlag(Qt::ShiftModifier);
        m_handle.transform = corner_transform(m_handle.start_bounds, corner, target, keep_aspect);
        m_handle.preview = transformed(m_handle.originals, m_handle.transform);
        m_handle.image_preview = transformed_images(m_handle.image_originals, m_handle.transform);
    }
    ++m_overlay_generation;
    refresh_selection_rect_inplace();
    repaint_inplace();
}

void InkCanvas::handle_commit_inplace()
{
    const HandleDrag drag = std::move(m_handle);
    m_handle = {};
    ++m_overlay_generation;
    update();
    if (m_store && drag.moved && drag.handle.kind == HandleKind::Shape)
        m_store->replace_strokes_inplace(m_selection.page, drag.preview);
    if (m_store && drag.moved && drag.handle.kind == HandleKind::Corner)
        m_store->transform_strokes_inplace(m_selection.page, m_selection.ids, drag.transform);
    refresh_selection_rect_inplace();
}

void InkCanvas::set_selection_inplace(Selection selection)
{
    const bool had = has_selection();
    if (m_selection.page >= 0)
        m_dirty_pages.insert(m_selection.page);
    const bool visible_change = has_selection() || selection.page >= 0;
    m_selection = std::move(selection);
    if (m_selection.page >= 0)
        m_dirty_pages.insert(m_selection.page);
    if (visible_change)
        overlay_event_inplace(OverlayEvent::ContentChanged);
    ++m_overlay_generation;
    update();
    refresh_selection_rect_inplace();
    if (had != has_selection())
        emit hasSelectionChanged();
}

QRectF InkCanvas::selection_item_rect() const
{
    const int page = m_selection.page;
    if (page < 0 || page >= static_cast<int>(m_layout.rects.size()))
        return {};
    const QRectF bounds = shown_bounds().translated(m_selection.offset);
    const QPointF top_left = page_to_content(m_layout, page, m_zoom, bounds.topLeft()) - m_origin;
    return QRectF(top_left, bounds.size() * m_zoom)
        .adjusted(-selection_pad_px - handle_halo_px, -selection_pad_px - handle_halo_px, selection_pad_px + handle_halo_px,
            selection_pad_px + handle_halo_px);
}

void InkCanvas::refresh_selection_rect_inplace()
{
    const QRectF next = selection_item_rect();
    if (next == m_selection_rect)
        return;
    m_selection_rect = next;
    emit selectionRectChanged();
}

void InkCanvas::touchEvent(QTouchEvent* event)
{
    event->accept();
    tap_track_inplace(*event);
    if (pen_near() || pointer_active()) {
        touch_drop_inplace();
        return;
    }
    if (event->type() == QEvent::TouchEnd || event->type() == QEvent::TouchCancel) {
        touch_end_inplace();
        return;
    }
    touch_update_inplace(event->points());
}

void InkCanvas::touchUngrabEvent()
{
    touch_drop_inplace();
}

void InkCanvas::touch_update_inplace(const QList<QEventPoint>& points)
{
    std::vector<QPointF> held;
    for (const QEventPoint& point : points)
        if (point.state() != QEventPoint::Released && held.size() < 2)
            held.push_back(point.position());
    if (held.empty())
        return;
    m_flick_timer.stop();
    const QPointF center = held.size() == 2 ? (held[0] + held[1]) / 2.0 : held[0];
    const double spread = held.size() == 2 ? std::max(distance(held[0], held[1]), 1.0) : 0.0;
    const int fingers = static_cast<int>(held.size());
    const qint64 now = m_clock.elapsed();
    if (fingers != m_touch.fingers) {
        if (m_eink && m_touch.fingers > 0)
            touch_apply_inplace(m_touch.held_center, m_touch.held_distance);
        m_touch = {fingers, center, spread, m_zoom, {}, center, spread, now};
        return;
    }
    m_touch.held_center = center;
    m_touch.held_distance = spread;
    if (!m_eink || now - m_touch.applied_ms >= eink_touch_step_ms)
        touch_apply_inplace(center, spread);
    m_touch.samples.emplace_back(now, center);
    std::erase_if(m_touch.samples, [now](const auto& sample) { return now - sample.first > flick_window_ms; });
}

void InkCanvas::touch_apply_inplace(QPointF center, double spread)
{
    const double before = m_zoom;
    const QPointF origin = m_origin;
    if (m_touch.fingers == 2)
        zoomBy(spread / m_touch.start_distance * m_touch.start_zoom / m_zoom, center);
    scroll_by_inplace(m_touch.last_center - center);
    m_touch.last_center = center;
    m_touch.applied_ms = m_clock.elapsed();
    if (before != m_zoom || origin != m_origin)
        overlay_event_inplace(OverlayEvent::LiveStart);
}

void InkCanvas::touch_drop_inplace()
{
    if (m_touch.fingers == 0)
        return;
    m_touch = {};
    overlay_event_inplace(OverlayEvent::LiveEnd);
}

void InkCanvas::touch_end_inplace()
{
    if (m_eink && m_touch.fingers > 0)
        touch_apply_inplace(m_touch.held_center, m_touch.held_distance);
    const TouchGesture touch = m_touch;
    touch_drop_inplace();
    if (touch.fingers != 1 || touch.samples.size() < 2)
        return;
    const auto& [first_ms, first_point] = touch.samples.front();
    const auto& [last_ms, last_point] = touch.samples.back();
    const auto elapsed = static_cast<double>(std::max<qint64>(last_ms - first_ms, 1));
    const QPointF velocity = (first_point - last_point) / elapsed;
    if (std::hypot(velocity.x(), velocity.y()) < flick_min_speed)
        return;
    if (m_eink) {
        scroll_by_inplace(velocity * flick_decay_ms);
        return;
    }
    m_flick_velocity = velocity;
    m_flick_last_ms = m_clock.elapsed();
    m_flick_timer.start();
}

void InkCanvas::flick_step_inplace()
{
    const qint64 now = m_clock.elapsed();
    const auto elapsed = static_cast<double>(now - m_flick_last_ms);
    m_flick_last_ms = now;
    const QPointF before = m_origin;
    scroll_by_inplace(m_flick_velocity * elapsed);
    m_flick_velocity *= std::exp(-elapsed / flick_decay_ms);
    if (std::hypot(m_flick_velocity.x(), m_flick_velocity.y()) < flick_stop_speed || before == m_origin)
        m_flick_timer.stop();
}

void InkCanvas::scroll_by_inplace(QPointF delta)
{
    set_view_inplace(m_zoom, m_origin + delta);
}

void InkCanvas::set_view_inplace(double zoom, QPointF content_origin)
{
    overlay_recover_inplace();
    const double next_zoom = std::clamp(zoom, min_zoom, max_zoom);
    const bool zoom_changed = !qFuzzyCompare(next_zoom, m_zoom);
    m_zoom = next_zoom;
    if (zoom_changed) {
        relayout_inplace();
        m_settle_timer.start();
        ++m_overlay_generation;
    }
    const QSizeF content = m_layout.content_size;
    const QPointF clamped(std::clamp(content_origin.x(), 0.0, std::max(0.0, content.width() - width())),
        std::clamp(content_origin.y(), 0.0, std::max(0.0, content.height() - height())));
    const QPointF before = m_origin;
    m_origin = m_eink ? pixel_snapped(clamped, pixel_ratio()) : clamped;
    if (zoom_changed || before != m_origin)
        overlay_event_inplace(OverlayEvent::ContentChanged);
    if (zoom_changed)
        emit zoomChanged();
    if (before.x() != m_origin.x())
        emit contentXChanged();
    if (before.y() != m_origin.y())
        emit contentYChanged();
    update_current_page_inplace();
    refresh_selection_rect_inplace();
    if (!m_settle_timer.isActive())
        request_rasters_inplace();
    update();
}

void InkCanvas::document_reset_inplace()
{
    m_overlay.unconfirmed.clear();
    m_renderer->cancel_all();
    m_rasters.clear();
    m_render_reset = true;
    const std::uint64_t generation = m_live.generation + 1;
    m_live = {};
    m_live.generation = generation;
    m_hold_timer.stop();
    m_flash_timer.stop();
    m_erase = {};
    m_lasso = {};
    clearSelection();
    overlay_event_inplace(OverlayEvent::ContentChanged);
    m_fit_mode = true;
    m_origin = QPointF();
    if (width() > 0)
        m_zoom = std::clamp(fit_width_zoom(page_sizes(), width()), min_zoom, max_zoom);
    relayout_inplace();
    emit zoomChanged();
    emit contentYChanged();
    set_view_inplace(m_zoom, m_origin);
}

void InkCanvas::pages_changed_inplace()
{
    m_rasters.clear();
    m_render_reset = true;
    overlay_event_inplace(OverlayEvent::ContentChanged);
    clearSelection();
    relayout_inplace();
    set_view_inplace(m_zoom, m_origin);
}

void InkCanvas::page_changed_inplace(int page)
{
    m_dirty_pages.insert(page);
    overlay_event_inplace(OverlayEvent::ContentChanged);
    update_when_quiet_inplace();
    if (page != m_selection.page || m_selection.dragging || m_handle.active || !m_store)
        return;
    const Selection selection = selection_of(page, m_selection.ids);
    if (selection.page < 0) {
        clearSelection();
        return;
    }
    set_selection_inplace(selection);
}

void InkCanvas::relayout_inplace()
{
    const double before = m_layout.content_size.height();
    m_layout = layout_pages(page_sizes(), m_zoom, width());
    if (m_eink)
        m_layout = pixel_snapped(std::move(m_layout), pixel_ratio());
    if (before != m_layout.content_size.height())
        emit contentHeightChanged();
}

void InkCanvas::update_current_page_inplace()
{
    const int page = std::max(0, page_nearest(m_layout, m_origin.y() + height() / 2.0));
    if (page == m_current_page)
        return;
    m_current_page = page;
    emit currentPageChanged();
}

std::vector<QSizeF> InkCanvas::page_sizes() const
{
    std::vector<QSizeF> sizes;
    if (!m_store)
        return sizes;
    for (const Page& page : m_store->document().pages)
        sizes.emplace_back(page.width_pt, page.height_pt);
    return sizes;
}

std::pair<int, int> InkCanvas::visible_pages() const
{
    const int count = static_cast<int>(m_layout.rects.size());
    if (count == 0)
        return {0, -1};
    const int first = std::max(0, page_nearest(m_layout, m_origin.y()));
    const int last = std::max(first, page_nearest(m_layout, m_origin.y() + height()));
    return {first, std::min(last, count - 1)};
}

int InkCanvas::page_for_point(QPointF item_point) const
{
    return page_at(m_layout, item_point + m_origin);
}

std::vector<std::uint64_t> InkCanvas::hidden_ids(int page) const
{
    std::vector<std::uint64_t> ids;
    const auto erased = m_erase.hits.find(page);
    if (erased != m_erase.hits.end())
        ids = erased->second;
    if (m_selection.page == page)
        ids = merged_ids(std::move(ids), m_selection.ids);
    return ids;
}

float InkCanvas::raster_target(int page) const
{
    const double wanted = m_zoom * m_window->effectiveDevicePixelRatio();
    if (!m_eink)
        return std::min(static_cast<float>(wanted), static_cast<float>(desktop_max_ppp));
    const Page& model = m_store->document().pages[static_cast<std::size_t>(page)];
    const auto [first, last] = visible_pages();
    return static_cast<float>(eink_raster_ppp(wanted, QSizeF(model.width_pt, model.height_pt),
        page >= first && page <= last, last - first + 1));
}

void InkCanvas::request_rasters_inplace()
{
    if (!m_store || !m_window || !isVisible() || m_store->document().pdf_path.isEmpty())
        return;
    const auto [first, last] = visible_pages();
    const auto& pages = m_store->document().pages;
    const int count = static_cast<int>(pages.size());
    for (int page = std::max(0, first - 1); page <= std::min(last + 1, count - 1); ++page) {
        const int pdf_index = pages[static_cast<std::size_t>(page)].pdf_index;
        PageRaster& raster = m_rasters[page];
        const float target = raster_target(page);
        if (pdf_index < 0 || std::abs(raster.requested_ppp - target) < 1e-3f)
            continue;
        raster.requested_ppp = target;
        m_renderer->request(m_store->document().pdf_path, pdf_index, target);
    }
}

void InkCanvas::raster_ready_inplace(const QString& path, int page, float pixels_per_point, const QImage& image)
{
    if (!m_store || !isVisible() || path != m_store->document().pdf_path || image.isNull())
        return;
    const auto& pages = m_store->document().pages;
    for (std::size_t i = 0; i < pages.size(); ++i) {
        if (pages[i].pdf_index != page)
            continue;
        const auto found = m_rasters.find(static_cast<int>(i));
        if (found == m_rasters.end())
            continue;
        PageRaster& raster = found->second;
        if (std::abs(raster.requested_ppp - pixels_per_point) > 1e-3f && raster.shown_ppp > 0)
            continue;
        raster.pending = image;
        raster.pending_ppp = pixels_per_point;
        overlay_event_inplace(OverlayEvent::BackgroundChanged);
        update_when_quiet_inplace();
    }
}

static void drop_rasters_inplace(CanvasNode& root)
{
    for (auto& [page, nodes] : root.pages) {
        delete nodes.image;
        nodes.image = nullptr;
    }
}

QSGNode* InkCanvas::updatePaintNode(QSGNode* old_node, UpdatePaintNodeData*)
{
    auto* root = static_cast<CanvasNode*>(old_node);
    if (!isVisible()) {
        if (root)
            drop_rasters_inplace(*root);
        return root;
    }
    ++m_overlay.synced_frames;
    if (!root)
        root = new CanvasNode;
    sync_latency_inplace();
    set_matrix_inplace(root, translation(-m_origin));
    sync_pages_inplace(*root);
    sync_live_inplace(*root);
    sync_overlay_inplace(*root);
    sync_laser_node_inplace(*root->laser, m_laser, m_laser.zoom == m_zoom ? laser_alpha(m_laser, m_clock.elapsed()) : 0.0f);
    prune_textures_inplace(*root);
    return root;
}

void InkCanvas::sync_pages_inplace(CanvasNode& root)
{
    const int count = m_store ? static_cast<int>(m_store->document().pages.size()) : 0;
    const auto [first, last] = visible_pages();
    const bool rasters_are_new = m_render_reset;
    const bool reset = m_render_reset || count != static_cast<int>(m_layout.rects.size());
    m_render_reset = false;
    const int margin = m_eink ? eink_page_node_margin : page_node_margin;
    for (auto it = root.pages.begin(); it != root.pages.end();) {
        if (!reset && it->first >= first - margin && it->first <= last + margin) {
            ++it;
            continue;
        }
        root.pages_layer->removeChildNode(it->second.transform);
        delete it->second.transform;
        if (!rasters_are_new)
            m_rasters.erase(it->first);
        it = root.pages.erase(it);
    }
    if (reset) {
        root.image_textures.by_id.clear();
        root.overlay_generation = m_overlay_generation + 1;
    }
    if (count != static_cast<int>(m_layout.rects.size()))
        return;
    for (int page = std::max(0, first - 1); page <= std::min(last + 1, count - 1); ++page) {
        if (root.pages.contains(page))
            continue;
        PageNodes nodes = make_page_nodes(window(), m_store->document().pages[static_cast<std::size_t>(page)]);
        root.pages_layer->appendChildNode(nodes.transform);
        root.pages.emplace(page, std::move(nodes));
    }
    const bool idle = !pointer_active() && (m_eink || m_clock.elapsed() - m_last_input_ms > idle_after_ms);
    for (auto& [page, nodes] : root.pages) {
        set_matrix_inplace(nodes.transform, page_matrix(m_layout, page, m_zoom));
        sync_raster_inplace(root, page);
        if (!nodes.built || m_dirty_pages.contains(page)) {
            sync_page_strokes_inplace(root, page);
            sync_page_images_inplace(root, page);
        }
        if (!nodes.built || idle)
            nodes.chunk_slots = with_spares(nodes, std::move(nodes.chunk_slots));
    }
    m_dirty_pages.clear();
}

void InkCanvas::sync_page_strokes_inplace(CanvasNode& root, int page)
{
    PageNodes& nodes = root.pages.at(page);
    const std::vector<Stroke>& strokes = m_store->document().pages[static_cast<std::size_t>(page)].strokes;
    const std::vector<StrokeChunk> chunks = chunk_strokes(strokes, hidden_ids(page));
    nodes.chunk_slots = synced_slots(nodes, std::move(nodes.chunk_slots), strokes, chunks);
    nodes.built = true;
}

void InkCanvas::sync_page_images_inplace(CanvasNode& root, int page)
{
    PageNodes& nodes = root.pages.at(page);
    const std::vector<PageImage>& images = m_store->document().pages[static_cast<std::size_t>(page)].images;
    if (images.empty() && nodes.image_key.empty())
        return;
    const std::vector<PageImage> shown = images_without(images, hidden_ids(page));
    ImageLayerKey key = image_layer_key(shown);
    if (key == nodes.image_key)
        return;
    ensure_textures_inplace(root.image_textures, window(), shown);
    fill_image_layer_inplace(nodes.image_layer, window(), root.image_textures, shown);
    nodes.image_key = std::move(key);
}

void InkCanvas::prune_textures_inplace(CanvasNode& root)
{
    if (root.image_textures.by_id.empty() || pointer_active())
        return;
    std::set<std::uint64_t> keep(root.overlay_image_ids.begin(), root.overlay_image_ids.end());
    for (const auto& [page, nodes] : root.pages)
        for (const auto& entry : nodes.image_key)
            keep.insert(entry.first);
    ::prune_textures_inplace(root.image_textures, keep);
}

void InkCanvas::sync_raster_inplace(CanvasNode& root, int page)
{
    const auto found = m_rasters.find(page);
    if (found == m_rasters.end() || found->second.pending.isNull())
        return;
    PageNodes& nodes = root.pages.at(page);
    PageRaster& raster = found->second;
    const Page& model = m_store->document().pages[static_cast<std::size_t>(page)];
    const bool fresh = !nodes.image;
    if (fresh) {
        nodes.image = window()->createImageNode();
        nodes.image->setOwnsTexture(true);
        nodes.image->setFiltering(QSGTexture::Linear);
    }
    nodes.image->setTexture(window()->createTextureFromImage(raster.pending));
    const QSizeF page_size(model.width_pt, model.height_pt);
    const QSizeF exact_size = QSizeF(raster.pending.size()) / std::max(raster.pending_ppp, 1e-3f);
    nodes.image->setRect(QRectF(QPointF(), m_eink ? exact_size : page_size));
    if (fresh)
        nodes.image_slot->appendChildNode(nodes.image);
    raster.shown_ppp = static_cast<float>(raster.pending.width()) / std::max(model.width_pt, 1.0f);
    raster.pending = QImage();
}

void InkCanvas::sync_live_inplace(CanvasNode& root)
{
    const auto target_page = root.pages.find(m_live.page);
    QSGGeometryNode* target = nullptr;
    if (!m_live.vertices.empty() && target_page != root.pages.end())
        target = live_target(target_page->second, m_live.stroke.kind);
    const bool live_alive = root.pages.contains(root.live_page);
    if (root.live && live_alive && root.live != target) {
        zero_vertices_inplace(root.live, root.live_written);
        root.live_written = 0;
    }
    if (root.live != target || !live_alive)
        root.live_written = 0;
    root.live = target;
    root.live_page = target ? m_live.page : -1;
    if (!target)
        return;
    upload_live_inplace(root);
}

void InkCanvas::upload_live_inplace(CanvasNode& root)
{
    const int needed = static_cast<int>(m_live.vertices.size() + m_live.cap.size());
    if (root.live_generation != m_live.generation)
        root.live_uploaded = 0;
    root.live_generation = m_live.generation;
    if (root.live->geometry()->vertexCount() < needed) {
        root.live->setGeometry(stream_geometry(std::max(live_min_capacity, needed * 2)).release());
        root.live_uploaded = 0;
        root.live_written = 0;
    }
    auto* data = static_cast<ColoredVertex*>(root.live->geometry()->vertexData());
    const Rgba rgba = m_live.flash ? flash_rgba(m_live.stroke, m_accent) : rgba_of(m_live.stroke);
    const int body = static_cast<int>(m_live.vertices.size());
    for (int i = root.live_uploaded; i < body; ++i)
        data[i] = colored(m_live.vertices[static_cast<std::size_t>(i)], rgba);
    for (std::size_t i = 0; i < m_live.cap.size(); ++i)
        data[body + static_cast<int>(i)] = colored(m_live.cap[i], rgba);
    if (root.live_written > needed)
        std::memset(data + needed, 0, static_cast<std::size_t>(root.live_written - needed) * sizeof(ColoredVertex));
    root.live_uploaded = body;
    root.live_written = needed;
    root.live->geometry()->markVertexDataDirty();
    root.live->markDirty(QSGNode::DirtyGeometry);
}

void InkCanvas::sync_overlay_inplace(CanvasNode& root)
{
    const int page = m_lasso.active ? m_lasso.page : m_selection.page;
    const bool valid = page >= 0 && page < static_cast<int>(m_layout.rects.size()) && m_store;
    set_matrix_inplace(root.overlay, valid ? page_matrix(m_layout, page, m_zoom) : QMatrix4x4());
    set_matrix_inplace(root.selection_shift, translation(m_selection.offset));
    if (root.overlay_generation == m_overlay_generation)
        return;
    root.overlay_generation = m_overlay_generation;
    set_line_color_inplace(root.lasso, m_accent);
    set_line_color_inplace(root.selection_frame, m_accent);
    const double dash = dash_px / m_zoom;
    const bool lasso = valid && m_lasso.active;
    const bool closed = m_lasso.mode == LassoMode::Rectangle;
    set_geometry_inplace(root.lasso, line_geometry(lasso ? dashed_lines(lasso_outline(m_lasso), dash, closed) : std::vector<InkVertex> {}));
    const bool selected = valid && m_selection.page >= 0;
    ChunkVertices vertices;
    std::vector<InkVertex> frame;
    std::vector<ColoredVertex> handles;
    std::vector<PageImage> images;
    if (selected) {
        const std::vector<Stroke> shown = shown_selection();
        for (const Stroke& stroke : shown)
            vertices = with_stroke(std::move(vertices), stroke);
        images = shown_images();
        const double pad = selection_pad_px / m_zoom;
        const QRectF padded = shown_bounds().adjusted(-pad, -pad, pad, pad);
        frame = dashed_lines(rect_corners(padded), dash, true);
        handles = handle_vertices(handles_for(shown, images.size(), padded), m_zoom, m_accent);
    }
    ensure_textures_inplace(root.image_textures, window(), images);
    fill_image_layer_inplace(root.selection_images, window(), root.image_textures, images);
    root.overlay_image_ids = image_ids(images);
    set_geometry_inplace(root.selection_highlight, colored_geometry(vertices.highlight));
    set_geometry_inplace(root.selection_fill, colored_geometry(vertices.fill));
    set_geometry_inplace(root.selection_pen, colored_geometry(vertices.pen));
    set_geometry_inplace(root.selection_frame, line_geometry(frame));
    set_geometry_inplace(root.selection_handles, colored_geometry(handles));
}

void InkCanvas::repaint_inplace()
{
    if (m_overlay.state.phase == OverlayPhase::Writing)
        return;
    const qint64 waited = m_clock.elapsed() - m_last_repaint_ms;
    if (m_eink && !m_live.active && waited < eink_repaint_ms) {
        if (!m_repaint_timer.isActive())
            m_repaint_timer.start(static_cast<int>(eink_repaint_ms - waited));
        return;
    }
    m_last_repaint_ms = m_clock.elapsed();
    update();
}

void InkCanvas::sync_latency_inplace()
{
    if (!m_latency.enabled)
        return;
    m_latency.synced.insert(m_latency.synced.end(), m_latency.pending.begin(), m_latency.pending.end());
    m_latency.pending.clear();
}

void InkCanvas::frame_swapped_inplace()
{
    if (m_latency.synced.empty())
        return;
    const qint64 now_ns = m_latency.clock.nsecsElapsed();
    const qint64 now_ms = m_latency.clock.msecsSinceReference() + now_ns / 1000000;
    for (const LatencyStamp& stamp : m_latency.synced) {
        m_latency.handler_ms.push_back(static_cast<double>(now_ns - stamp.handled_ns) / 1e6);
        const qint64 since_event = now_ms - stamp.event_ms;
        if (since_event >= 0 && since_event < 1000)
            m_latency.event_ms.push_back(static_cast<double>(since_event));
    }
    m_latency.synced.clear();
    if (now_ns - m_latency.last_report < 2000000000LL)
        return;
    m_latency.last_report = now_ns;
    std::fprintf(stderr, "quill latency: n=%zu handler->swap avg %.2f ms p95 %.2f ms | event->swap avg %.2f ms p95 %.2f ms\n",
        m_latency.handler_ms.size(), mean(m_latency.handler_ms), percentile(m_latency.handler_ms, 0.95),
        mean(m_latency.event_ms), percentile(m_latency.event_ms, 0.95));
    m_latency.handler_ms.clear();
    m_latency.event_ms.clear();
}
