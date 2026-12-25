#include "canvas_tests.h"

#include "crossing_lines.h"

#include "documentstore.h"
#include "geometry.h"
#include "inkcanvas.h"
#include "shaperecognition.h"
#include "strokegeometry.h"
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QFile>
#include <QTemporaryDir>
#include <QPointingDevice>
#include <QTabletEvent>
#include <QQuickRenderControl>
#include <QQuickRenderTarget>
#include <QQuickWindow>
#include <QTimer>
#include <rhi/qrhi.h>
#include <QSGRendererInterface>
#include <QTest>
#include <QSGGeometryNode>
#include <private/qquickitem_p.h>
#include <qpa/qwindowsysteminterface.h>
#include <algorithm>
#include <cmath>
#include <memory>

namespace {

Stroke wavy_stroke(std::uint64_t id, int count, QPointF origin, StrokeKind kind = StrokeKind::Pen)
{
    Stroke stroke;
    stroke.id = id;
    stroke.kind = kind;
    stroke.width = kind == StrokeKind::Pen ? 1.5f : 12.0f;
    for (int i = 0; i < count; ++i) {
        const float step = static_cast<float>(i);
        stroke.points.push_back({static_cast<float>(origin.x()) + step * 1.3f,
            static_cast<float>(origin.y()) + 6.0f * std::sin(step * 0.31f + static_cast<float>(id)),
            0.5f + 0.4f * std::sin(step * 0.17f)});
    }
    return stroke;
}

std::vector<InkPoint> line_points(int count, float pressure)
{
    std::vector<InkPoint> points;
    for (int i = 0; i < count; ++i)
        points.push_back({static_cast<float>(i) * 4.0f, 10.0f, pressure});
    return points;
}

float max_offset_from_line(const std::vector<InkVertex>& vertices, float line_y)
{
    float offset = 0;
    for (const InkVertex& vertex : vertices)
        offset = std::max(offset, std::abs(vertex.y - line_y));
    return offset;
}

Document blank_document(int pages)
{
    Document document;
    for (int i = 0; i < pages; ++i)
        document.pages.push_back(Page {});
    return document;
}

struct OffscreenTarget {
    std::unique_ptr<QRhiTexture> texture;
    std::unique_ptr<QRhiRenderBuffer> depth_stencil;
    std::unique_ptr<QRhiTextureRenderTarget> target;
    std::unique_ptr<QRhiRenderPassDescriptor> pass;
};

struct CanvasFixture {
    QQuickRenderControl control;
    DocumentStore store;
    QQuickWindow window {&control};
    OffscreenTarget offscreen;
    InkCanvas* canvas = nullptr;
};

OffscreenTarget make_offscreen_target(QRhi* rhi, QSize size)
{
    OffscreenTarget result;
    result.texture.reset(rhi->newTexture(QRhiTexture::RGBA8, size, 1, QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource));
    if (!result.texture->create())
        return {};
    result.depth_stencil.reset(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size, 1));
    if (!result.depth_stencil->create())
        return {};
    QRhiTextureRenderTargetDescription description {QRhiColorAttachment(result.texture.get())};
    description.setDepthStencilBuffer(result.depth_stencil.get());
    result.target.reset(rhi->newTextureRenderTarget(description));
    result.pass.reset(result.target->newCompatibleRenderPassDescriptor());
    result.target->setRenderPassDescriptor(result.pass.get());
    if (!result.target->create())
        return {};
    return result;
}

void render_frame_inplace(CanvasFixture& fixture)
{
    fixture.control.polishItems();
    fixture.control.beginFrame();
    fixture.control.sync();
    fixture.control.render();
    fixture.control.endFrame();
}

QImage read_target(CanvasFixture& fixture)
{
    QRhi* rhi = fixture.window.rhi();
    QRhiCommandBuffer* buffer = nullptr;
    if (rhi->beginOffscreenFrame(&buffer) != QRhi::FrameOpSuccess)
        return {};
    QRhiReadbackResult result;
    QRhiResourceUpdateBatch* batch = rhi->nextResourceUpdateBatch();
    batch->readBackTexture(QRhiReadbackDescription(fixture.offscreen.texture.get()), &result);
    buffer->resourceUpdate(batch);
    rhi->endOffscreenFrame();
    const QImage image(reinterpret_cast<const uchar*>(result.data.constData()), result.pixelSize.width(),
        result.pixelSize.height(), QImage::Format_RGBA8888_Premultiplied);
    const QImage upright = rhi->isYUpInFramebuffer() ? image.flipped(Qt::Vertical) : image.copy();
    return upright.convertToFormat(QImage::Format_ARGB32);
}

QImage grab(CanvasFixture& fixture)
{
    render_frame_inplace(fixture);
    return read_target(fixture);
}

std::unique_ptr<CanvasFixture> make_fixture(Document document)
{
    auto fixture = std::make_unique<CanvasFixture>();
    const QSize size(600, 800);
    fixture->window.setColor(QColor(40, 40, 40));
    fixture->window.setGeometry(QRect(QPoint(0, 0), size));
    fixture->canvas = new InkCanvas(fixture->window.contentItem());
    fixture->canvas->setSize(QSizeF(size));
    fixture->store.reset_inplace(std::move(document));
    fixture->canvas->set_store(&fixture->store);
    if (!fixture->control.initialize())
        return nullptr;
    if (fixture->window.rendererInterface()->graphicsApi() != QSGRendererInterface::OpenGL)
        return nullptr;
    fixture->offscreen = make_offscreen_target(fixture->window.rhi(), size);
    if (!fixture->offscreen.target)
        return nullptr;
    fixture->window.setRenderTarget(QQuickRenderTarget::fromRhiRenderTarget(fixture->offscreen.target.get()));
    CanvasFixture* raw = fixture.get();
    const auto schedule = [raw] { QTimer::singleShot(0, &raw->window, [raw] { render_frame_inplace(*raw); }); };
    QObject::connect(&fixture->control, &QQuickRenderControl::renderRequested, &fixture->window, schedule);
    QObject::connect(&fixture->control, &QQuickRenderControl::sceneChanged, &fixture->window, schedule);
    render_frame_inplace(*fixture);
    return fixture;
}

QImage saved(QImage image, const QString& name)
{
    const QString directory = qEnvironmentVariable("QUILL_TEST_GRABS");
    if (!directory.isEmpty())
        image.save(directory + QStringLiteral("/") + name + QStringLiteral(".png"));
    return image;
}

int dark_pixels(const QImage& image)
{
    int count = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            count += qGray(image.pixel(x, y)) < 80 ? 1 : 0;
    return count;
}

QPoint item_point(InkCanvas* canvas, int page, QPointF page_point)
{
    return (page_to_content(canvas->page_layout(), page, canvas->zoom(), page_point)
        - QPointF(canvas->content_x(), canvas->content_y()))
        .toPoint();
}

void drag_mouse(QWindow* window, const std::vector<QPoint>& path)
{
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, path.front());
    for (std::size_t i = 1; i < path.size(); ++i)
        QTest::mouseMove(window, path[i]);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, path.back());
}

std::vector<QPoint> horizontal_path(QPoint start, int length, int steps)
{
    std::vector<QPoint> path;
    for (int i = 0; i <= steps; ++i)
        path.push_back(start + QPoint(length * i / steps, (i % 2) * 2));
    return path;
}

void send_tablet(QWindow* window, const QPointingDevice* device, QEvent::Type type, QPointF position, double pressure)
{
    const Qt::MouseButtons buttons = type == QEvent::TabletRelease ? Qt::NoButton : Qt::LeftButton;
    QTabletEvent event(type, device, position, window->mapToGlobal(position), pressure, 0, 0, 0, 0, 0, Qt::NoModifier,
        Qt::LeftButton, buttons);
    QCoreApplication::sendEvent(window, &event);
}

void tablet_drag(QWindow* window, const QPointingDevice* device, const std::vector<QPoint>& path, double pressure)
{
    send_tablet(window, device, QEvent::TabletPress, path.front(), pressure);
    for (std::size_t i = 1; i < path.size(); ++i)
        send_tablet(window, device, QEvent::TabletMove, path[i], pressure);
    send_tablet(window, device, QEvent::TabletRelease, path.back(), 0);
}

void system_tablet(QWindow* window, const QPointingDevice* device, QPointF position, double pressure, Qt::MouseButtons buttons)
{
    QWindowSystemInterface::handleTabletEvent(window, device, position, window->mapToGlobal(position), buttons, pressure,
        0, 0, 0, 0, 0, Qt::NoModifier);
    QWindowSystemInterface::flushWindowSystemEvents();
}

int changed_pixels(const QImage& before, const QImage& after)
{
    if (before.size() != after.size())
        return -1;
    int count = 0;
    for (int y = 0; y < before.height(); ++y)
        for (int x = 0; x < before.width(); ++x)
            count += before.pixel(x, y) != after.pixel(x, y) ? 1 : 0;
    return count;
}

int empty_geometry_nodes_below(const QSGNode* node)
{
    int count = 0;
    const bool isolated = node->parent() && node->parent()->type() == QSGNode::ClipNodeType;
    if (isolated && node->type() == QSGNode::GeometryNodeType) {
        const auto* geometry_node = static_cast<const QSGGeometryNode*>(node);
        count += geometry_node->geometry() && geometry_node->geometry()->vertexCount() == 0 ? 1 : 0;
    }
    for (const QSGNode* child = node->firstChild(); child; child = child->nextSibling())
        count += empty_geometry_nodes_below(child);
    return count;
}

int empty_geometry_nodes(InkCanvas* canvas)
{
    const QSGNode* root = QQuickItemPrivate::get(canvas)->paintNode;
    return root ? empty_geometry_nodes_below(root) : -1;
}

QByteArray square_pdf()
{
    const QByteArray content = "0 0 0 rg 100 300 300 300 re f\n";
    const QList<QByteArray> objects = {"<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Contents 4 0 R >>",
        "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "endstream"};
    QByteArray pdf = "%PDF-1.4\n";
    QList<qsizetype> offsets;
    for (qsizetype i = 0; i < objects.size(); ++i) {
        offsets.append(pdf.size());
        pdf += QByteArray::number(i + 1) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const qsizetype xref = pdf.size();
    pdf += "xref\n0 " + QByteArray::number(objects.size() + 1) + "\n0000000000 65535 f \n";
    for (const qsizetype offset : offsets)
        pdf += QByteArray::number(offset).rightJustified(10, '0') + " 00000 n \n";
    pdf += "trailer\n<< /Size " + QByteArray::number(objects.size() + 1) + " /Root 1 0 R >>\nstartxref\n"
        + QByteArray::number(xref) + "\n%%EOF\n";
    return pdf;
}

std::vector<Stroke> page_strokes(int count)
{
    std::vector<Stroke> strokes;
    for (int i = 0; i < count; ++i) {
        const QPointF origin(20 + (i % 4) * 130, 20 + (i / 4) * 1.6);
        strokes.push_back(wavy_stroke(static_cast<std::uint64_t>(i + 1), 80, origin));
    }
    return strokes;
}

std::vector<QPoint> rect_path(InkCanvas* canvas, QRectF rect, int steps_per_edge)
{
    const std::vector<QPointF> corners = {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft(), rect.topLeft()};
    std::vector<QPoint> path;
    for (std::size_t edge = 0; edge + 1 < corners.size(); ++edge)
        for (int i = 0; i < steps_per_edge; ++i)
            path.push_back(item_point(canvas, 0, corners[edge] + (corners[edge + 1] - corners[edge]) * (static_cast<double>(i) / steps_per_edge)));
    path.push_back(item_point(canvas, 0, corners.back()));
    return path;
}

std::vector<InkPoint> page_points(InkCanvas* canvas, const std::vector<QPoint>& path)
{
    std::vector<InkPoint> points;
    for (const QPoint& point : path) {
        const QPointF page_point = canvas->item_to_page(0, QPointF(point));
        points.push_back({static_cast<float>(page_point.x()), static_cast<float>(page_point.y()), 1.0f});
    }
    return points;
}

void drag_mouse_and_hold(QWindow* window, const std::vector<QPoint>& path, int hold_ms)
{
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, path.front());
    for (std::size_t i = 1; i < path.size(); ++i)
        QTest::mouseMove(window, path[i]);
    QTest::qWait(hold_ms);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, path.back());
}

Stroke circle_stroke(std::uint64_t id, QPointF center, float radius)
{
    Stroke stroke;
    stroke.id = id;
    stroke.width = 2.0f;
    for (int i = 0; i <= 72; ++i) {
        const double angle = 2.0 * 3.14159265358979 * i / 72.0;
        stroke.points.push_back({static_cast<float>(center.x() + radius * std::cos(angle)),
            static_cast<float>(center.y() + radius * std::sin(angle)), 0.8f});
    }
    return stroke;
}

std::vector<InkPoint> polygon(const std::vector<QPointF>& corners)
{
    std::vector<InkPoint> points;
    for (const QPointF& corner : corners)
        points.push_back({static_cast<float>(corner.x()), static_cast<float>(corner.y()), 1.0f});
    return points;
}

std::vector<InkPoint> star(int spikes, double outer, double inner)
{
    std::vector<QPointF> corners;
    for (int i = 0; i < spikes * 2; ++i) {
        const double angle = 3.14159265358979 * i / spikes;
        const double radius = i % 2 == 0 ? outer : inner;
        corners.emplace_back(100 + radius * std::cos(angle), 100 + radius * std::sin(angle));
    }
    return polygon(corners);
}

Stroke fill_square(std::uint64_t id, QRectF rect, std::uint32_t argb)
{
    Stroke stroke;
    stroke.id = id;
    stroke.kind = StrokeKind::Fill;
    stroke.argb = argb;
    stroke.points = polygon({rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()});
    return stroke;
}

Stroke shape_stroke(std::uint64_t id, ShapeKind kind, std::vector<QPointF> anchors)
{
    Stroke stroke;
    stroke.id = id;
    stroke.width = 2.0f;
    stroke.shape = ShapeGeometry {kind, std::move(anchors)};
    stroke.points = shape_points(*stroke.shape, 0.8f);
    return stroke;
}

Document shape_document(std::vector<Stroke> strokes)
{
    Document document = blank_document(1);
    document.next_stroke_id = strokes.size() + 1;
    document.pages[0].strokes = std::move(strokes);
    return document;
}

QPointF nearest_to(const std::vector<QPointF>& points, QPointF target)
{
    return *std::min_element(points.begin(), points.end(), [target](QPointF left, QPointF right) {
        return QLineF(left, target).length() < QLineF(right, target).length();
    });
}

std::vector<QPoint> straight_path(QPoint from, QPoint to, int steps)
{
    std::vector<QPoint> path;
    for (int i = 0; i <= steps; ++i)
        path.push_back(from + (to - from) * i / steps);
    return path;
}

void tap_mouse(QWindow* window, QPoint point)
{
    QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, point);
    QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, point);
}

const Stroke& stroke_with_id(const DocumentStore& store, std::uint64_t id)
{
    const auto& strokes = store.document().pages[0].strokes;
    return *std::find_if(strokes.begin(), strokes.end(), [id](const Stroke& stroke) { return stroke.id == id; });
}

bool is_rectangle(const ShapeGeometry& geometry)
{
    if (geometry.kind != ShapeKind::Rectangle || geometry.anchors.size() != 4)
        return false;
    for (std::size_t i = 0; i < 4; ++i) {
        const QPointF first = geometry.anchors[(i + 1) % 4] - geometry.anchors[i];
        const QPointF second = geometry.anchors[(i + 2) % 4] - geometry.anchors[(i + 1) % 4];
        const double dot = first.x() * second.x() + first.y() * second.y();
        if (std::abs(dot) > 1e-3 * QLineF(QPointF(), first).length() * QLineF(QPointF(), second).length())
            return false;
    }
    return true;
}

std::vector<InkPoint> circle_path_points(QPointF center, double radius, int steps)
{
    std::vector<InkPoint> points;
    for (int i = 0; i <= steps; ++i) {
        const double angle = 2.0 * 3.14159265358979 * i / steps;
        points.push_back({static_cast<float>(center.x() + radius * std::cos(angle)),
            static_cast<float>(center.y() + radius * std::sin(angle)), 1.0f});
    }
    return points;
}

std::vector<QPoint> item_path(InkCanvas* canvas, const std::vector<InkPoint>& points)
{
    std::vector<QPoint> path;
    for (const InkPoint& point : points)
        path.push_back(item_point(canvas, 0, QPointF(point.x, point.y)));
    return path;
}

QPoint item_of(InkCanvas* canvas, QPointF page_point)
{
    return item_point(canvas, 0, page_point);
}

QStringList gaps_between_fill_and_ink(const QImage& image, InkCanvas* canvas, double zoom_factor)
{
    QStringList gaps;
    const double half = crossing::half_width();
    for (const crossing::Region& region : crossing::regions()) {
        std::vector<QPointF> samples = crossing::corner_samples(region, 1.5 / zoom_factor);
        const std::vector<QPointF> edges = crossing::edge_samples(region, half + 0.75 / zoom_factor, int(40 * zoom_factor));
        samples.insert(samples.end(), edges.begin(), edges.end());
        for (const QPointF& sample : samples) {
            const QPoint pixel = item_of(canvas, sample);
            if (!image.rect().contains(pixel) || qGray(image.pixel(pixel)) < 100)
                continue;
            gaps.append(QString("%1,%2 gray %3").arg(sample.x()).arg(sample.y()).arg(qGray(image.pixel(pixel))));
        }
    }
    return gaps;
}

}

void CanvasTests::single_point_is_a_disc()
{
    const auto vertices = tessellate_points({{5, 5, 1}}, TessStyle {});
    QVERIFY(vertices.size() >= 24);
    QCOMPARE(vertices.size() % 3, 0u);
    QVERIFY(max_offset_from_line(vertices, 5) <= 0.76f);
}

void CanvasTests::straight_line_has_no_joins()
{
    const TessStyle style {2.0f, false, 0.04f};
    const auto single = tessellate_points({{0, 10, 1}}, style);
    const auto vertices = tessellate_points(line_points(10, 1), style);
    QCOMPARE(vertices.size(), single.size() * 2 + 9 * 6);
}

void CanvasTests::tessellation_has_no_nan()
{
    std::vector<InkPoint> points = {{0, 0, 0}, {0, 0, 1}, {1, 1, std::nanf("")}, {1, 1.0001f, 2}, {5, -3, -1},
        {std::nanf(""), 3, 1}, {2, 8, 0.5f}, {2, 8, 0.5f}, {-4, 8, 0.2f}};
    for (const InkVertex& vertex : tessellate_points(points, TessStyle {}))
        QVERIFY(std::isfinite(vertex.x) && std::isfinite(vertex.y));
}

void CanvasTests::width_scales_with_pressure()
{
    const TessStyle style {4.0f, true, 0.04f};
    const float light = max_offset_from_line(tessellate_points(line_points(8, 0.25f), style), 10);
    const float firm = max_offset_from_line(tessellate_points(line_points(8, 1.0f), style), 10);
    QVERIFY(std::abs(light - 0.5f) < 0.01f);
    QVERIFY(std::abs(firm - 2.0f) < 0.01f);
}

void CanvasTests::highlighter_ignores_pressure()
{
    const TessStyle style {12.0f, false, 0.04f};
    QVERIFY(std::abs(max_offset_from_line(tessellate_points(line_points(8, 0.1f), style), 10) - 6.0f) < 0.01f);
}

void CanvasTests::incremental_equals_batch()
{
    const Stroke stroke = wavy_stroke(7, 200, QPointF(10, 10));
    const TessStyle style = style_of(stroke);
    TessTail tail;
    std::vector<InkVertex> incremental;
    for (const InkPoint& point : stroke.points) {
        const TessStep step = tessellate_append(tail, point, style);
        incremental.insert(incremental.end(), step.vertices.begin(), step.vertices.end());
        tail = step.tail;
    }
    const auto cap = tessellate_cap(tail, style);
    incremental.insert(incremental.end(), cap.begin(), cap.end());
    const auto batch = tessellate_stroke(stroke);
    QCOMPARE(incremental.size(), batch.size());
    for (std::size_t i = 0; i < batch.size(); ++i)
        QVERIFY(incremental[i].x == batch[i].x && incremental[i].y == batch[i].y);
}

void CanvasTests::pressure_smoothing_converges()
{
    float pressure = 0.3f;
    for (int i = 0; i < 30; ++i)
        pressure = smooth_pressure(pressure, 0.9f);
    QVERIFY(std::abs(pressure - 0.9f) < 1e-3f);
    QCOMPARE(pen_pressure(0.0f), 0.3f);
    QCOMPARE(pen_pressure(1.0f), 1.0f);
}

void CanvasTests::layout_scales_with_zoom()
{
    const std::vector<QSizeF> sizes = {QSizeF(595, 842), QSizeF(842, 595)};
    const PageLayout layout = layout_pages(sizes, 2.0, 800);
    QCOMPARE(layout.rects.size(), 2u);
    QCOMPARE(layout.rects[0].size(), QSizeF(1190, 1684));
    QCOMPARE(layout.rects[0].top(), page_gap);
    QCOMPARE(layout.rects[1].top(), page_gap * 2 + 1684);
    QCOMPARE(layout.content_size.width(), 1684 + 2 * page_gap);
    QCOMPARE(layout.rects[1].left(), page_gap);
    QCOMPARE(layout.rects[0].center().x(), layout.rects[1].center().x());
}

void CanvasTests::fit_width_fills_viewport()
{
    const std::vector<QSizeF> sizes = {QSizeF(595, 842)};
    const double zoom = fit_width_zoom(sizes, 627);
    QVERIFY(std::abs(zoom - (627 - 2 * page_gap) / 595) < 1e-9);
    const PageLayout layout = layout_pages(sizes, zoom, 627);
    QVERIFY(std::abs(layout.rects[0].left() - page_gap) < 1e-9);
    QVERIFY(std::abs(layout.rects[0].right() - (627 - page_gap)) < 1e-9);
}

void CanvasTests::hit_page_from_content_point()
{
    const PageLayout layout = layout_pages({QSizeF(100, 200), QSizeF(100, 200)}, 1.0, 300);
    QCOMPARE(page_at(layout, QPointF(150, page_gap + 10)), 0);
    QCOMPARE(page_at(layout, QPointF(150, page_gap * 2 + 210)), 1);
    QCOMPARE(page_at(layout, QPointF(150, page_gap + 205)), -1);
    QCOMPARE(page_at(layout, QPointF(10, page_gap + 10)), -1);
    QCOMPARE(page_nearest(layout, 0), 0);
    QCOMPARE(page_nearest(layout, page_gap + 205), 0);
    QCOMPARE(page_nearest(layout, 1e6), 1);
    const QPointF page_point = content_to_page(layout, 1, 1.0, QPointF(150, page_gap * 2 + 210));
    QCOMPARE(page_point, QPointF(50, 10));
    QCOMPARE(page_to_content(layout, 1, 1.0, page_point), QPointF(150, page_gap * 2 + 210));
}

void CanvasTests::chunks_survive_removal()
{
    std::vector<Stroke> strokes = page_strokes(200);
    const auto before = chunk_strokes(strokes, {});
    QVERIFY(before.size() >= 6);
    strokes.erase(strokes.begin() + 100);
    const auto after = chunk_strokes(strokes, {});
    int changed = 0;
    for (const StrokeChunk& chunk : after)
        changed += std::none_of(before.begin(), before.end(),
                       [&chunk](const StrokeChunk& old) { return old.key == chunk.key; })
            ? 1
            : 0;
    QCOMPARE(changed, 1);
}

void CanvasTests::chunks_skip_hidden_strokes()
{
    const std::vector<Stroke> strokes = page_strokes(10);
    const auto chunks = chunk_strokes(strokes, {3, 4});
    std::size_t total = 0;
    for (const StrokeChunk& chunk : chunks) {
        total += chunk.indices.size();
        for (const int index : chunk.indices)
            QVERIFY(strokes[static_cast<std::size_t>(index)].id != 3 && strokes[static_cast<std::size_t>(index)].id != 4);
    }
    QCOMPARE(total, 8u);
}

void CanvasTests::dashed_lines_alternate()
{
    const auto vertices = dashed_lines({QPointF(0, 0), QPointF(20, 0)}, 5, false);
    QCOMPARE(vertices.size(), 4u);
    QCOMPARE(vertices[1].x, 5.0f);
    QCOMPARE(vertices[2].x, 10.0f);
    QCOMPARE(dashed_lines({QPointF(0, 0), QPointF(10, 0), QPointF(10, 10), QPointF(0, 10)}, 5, true).size(), 8u);
}

void CanvasTests::canvas_mouse_draws_stroke()
{
    auto fixture = make_fixture(blank_document(2));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_pen_width(4);
    QCOMPARE(canvas->page_layout().rects.size(), 2u);
    const QImage blank = grab(*fixture);
    const int before = dark_pixels(blank);
    drag_mouse(&fixture->window, horizontal_path(item_point(canvas, 0, QPointF(100, 100)), 200, 20));
    const auto& strokes = fixture->store.document().pages[0].strokes;
    QCOMPARE(strokes.size(), 1u);
    QVERIFY(strokes[0].points.size() >= 10);
    QCOMPARE(fixture->store.document().pages[1].strokes.size(), 0u);
    const QImage inked = saved(grab(*fixture), QStringLiteral("mouse_stroke"));
    QVERIFY(dark_pixels(inked) > before + 200);
}

void CanvasTests::canvas_eraser_is_one_undo_step()
{
    Document document = blank_document(2);
    document.pages[0].strokes = {wavy_stroke(1, 40, QPointF(100, 100)), wavy_stroke(2, 40, QPointF(100, 200)),
        wavy_stroke(3, 40, QPointF(100, 400))};
    document.next_stroke_id = 4;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Eraser));
    const QPoint top = item_point(canvas, 0, QPointF(120, 80));
    const QPoint bottom = item_point(canvas, 0, QPointF(120, 230));
    std::vector<QPoint> path;
    for (int i = 0; i <= 30; ++i)
        path.push_back(top + (bottom - top) * i / 30);
    drag_mouse(&fixture->window, path);
    const auto& strokes = fixture->store.document().pages[0].strokes;
    QCOMPARE(strokes.size(), 1u);
    QCOMPARE(strokes[0].id, 3u);
    fixture->store.undo();
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 3u);
    QVERIFY(!fixture->store.can_undo());
}

void CanvasTests::canvas_lasso_moves_selection()
{
    Document document = blank_document(1);
    document.pages[0].strokes = {wavy_stroke(1, 30, QPointF(100, 100)), wavy_stroke(2, 30, QPointF(100, 300))};
    document.next_stroke_id = 3;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    std::vector<QPoint> loop;
    for (const QPointF corner : {QPointF(80, 80), QPointF(160, 80), QPointF(160, 130), QPointF(80, 130), QPointF(80, 82)})
        loop.push_back(item_point(canvas, 0, corner));
    drag_mouse(&fixture->window, loop);
    QVERIFY(canvas->has_selection());
    const float before_x = fixture->store.document().pages[0].strokes[0].points[0].x;
    const QPoint grab = item_point(canvas, 0, QPointF(118, 100));
    drag_mouse(&fixture->window, {grab, grab + QPoint(20, 0), grab + QPoint(40, 0)});
    const auto& strokes = fixture->store.document().pages[0].strokes;
    QVERIFY(std::abs(strokes[0].points[0].x - before_x - 40 / canvas->zoom()) < 0.5);
    QCOMPARE(strokes[1].points[0].x, 100.0f);
    QVERIFY(canvas->has_selection());
    canvas->deleteSelection();
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
    QVERIFY(!canvas->has_selection());
}

void CanvasTests::canvas_zoom_keeps_anchor()
{
    auto fixture = make_fixture(blank_document(3));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    const QPointF anchor(300, 400);
    const int page = page_at(canvas->page_layout(), anchor + QPointF(canvas->content_x(), canvas->content_y()));
    const QPointF before = canvas->item_to_page(page, anchor);
    canvas->zoomBy(1.7, anchor);
    QVERIFY(std::abs(canvas->zoom() - 1.7 * fit_width_zoom({QSizeF(595, 842)}, 600)) < 1e-6);
    const QPointF after = canvas->item_to_page(page, anchor);
    QVERIFY(std::hypot(after.x() - before.x(), after.y() - before.y()) < 1e-6);
    canvas->scrollToPage(2);
    QCOMPARE(canvas->current_page(), 2);
}

void CanvasTests::canvas_tablet_pen_draws_and_eraser_end_erases()
{
    auto fixture = make_fixture(blank_document(1));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    const QPointingDevice pen("pen", 9001, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    const QPointingDevice eraser("eraser", 9001, QInputDevice::DeviceType::Stylus,
        QPointingDevice::PointerType::Eraser, QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    tablet_drag(&fixture->window, &pen, horizontal_path(item_point(canvas, 0, QPointF(100, 100)), 150, 15), 0.4);
    const auto& strokes = fixture->store.document().pages[0].strokes;
    QCOMPARE(strokes.size(), 1u);
    QCOMPARE(strokes[0].kind, StrokeKind::Pen);
    QVERIFY(std::abs(strokes[0].points.back().pressure - pen_pressure(0.4f)) < 0.01f);
    const QPoint top = item_point(canvas, 0, QPointF(150, 80));
    tablet_drag(&fixture->window, &eraser, {top, top + QPoint(0, 20), top + QPoint(0, 40)}, 0.5);
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 0u);
}

void CanvasTests::canvas_touch_scrolls_without_drawing()
{
    auto fixture = make_fixture(blank_document(3));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    QPointingDevice* screen = QTest::createTouchDevice();
    QTest::touchEvent(&fixture->window, screen).press(0, QPoint(300, 600));
    for (int i = 1; i <= 10; ++i)
        QTest::touchEvent(&fixture->window, screen).move(0, QPoint(300, 600 - i * 30));
    QTest::touchEvent(&fixture->window, screen).release(0, QPoint(300, 300));
    QVERIFY(canvas->content_y() >= 250);
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 0u);
    QCOMPARE(fixture->store.document().pages[1].strokes.size(), 0u);
}

void CanvasTests::canvas_shows_pdf_raster()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("square.pdf"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(square_pdf());
    file.close();
    Document document;
    document.pdf_path = path;
    Page page;
    page.pdf_index = 0;
    document.pages.push_back(page);
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    const QPoint inside = item_point(fixture->canvas, 0, QPointF(250, 392));
    QTRY_VERIFY_WITH_TIMEOUT(qGray(grab(*fixture).pixel(inside)) < 60, 5000);
    const QPoint outside = item_point(fixture->canvas, 0, QPointF(50, 100));
    QVERIFY(qGray(grab(*fixture).pixel(outside)) > 200);
}

void CanvasTests::canvas_live_ink_renders_mid_stroke()
{
    auto fixture = make_fixture(blank_document(1));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_pen_width(4);
    const QImage blank = grab(*fixture);
    const int empty_before = empty_geometry_nodes(canvas);
    const QPointingDevice pen("pen", 9002, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    const std::vector<QPoint> path = horizontal_path(item_point(canvas, 0, QPointF(100, 100)), 200, 20);
    system_tablet(&fixture->window, &pen, path.front(), 0.6, Qt::LeftButton);
    for (std::size_t i = 1; i < path.size(); ++i)
        system_tablet(&fixture->window, &pen, path[i], 0.6, Qt::LeftButton);
    const QImage inked = grab(*fixture);
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 0u);
    QVERIFY2(changed_pixels(blank, inked) > 200, qPrintable(QString::number(changed_pixels(blank, inked))));
    QCOMPARE(empty_before, 0);
    QCOMPARE(empty_geometry_nodes(canvas), 0);
    system_tablet(&fixture->window, &pen, path.back(), 0, Qt::NoButton);
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
}

void CanvasTests::canvas_every_tool_previews_mid_gesture()
{
    const std::vector<Tool> tools = {Tool::Pen, Tool::Highlighter, Tool::Lasso, Tool::Eraser};
    for (const Tool tool : tools) {
        Document document = blank_document(1);
        if (tool == Tool::Eraser)
            document.pages[0].strokes = {wavy_stroke(1, 60, QPointF(160, 60))};
        document.next_stroke_id = 2;
        auto fixture = make_fixture(std::move(document));
        QVERIFY(fixture);
        InkCanvas* canvas = fixture->canvas;
        canvas->set_tool(static_cast<int>(tool));
        canvas->set_pen_width(tool == Tool::Highlighter ? 14 : 4);
        canvas->set_color(QColor(0x20, 0x40, 0xd0));
        const QImage blank = grab(*fixture);
        const QPoint top = item_point(canvas, 0, QPointF(200, 30));
        const QPoint bottom = item_point(canvas, 0, QPointF(260, 120));
        QTest::mousePress(&fixture->window, Qt::LeftButton, Qt::NoModifier, top);
        for (int i = 1; i <= 20; ++i)
            QTest::mouseMove(&fixture->window, top + QPoint((i % 2) * 60, (bottom.y() - top.y()) * i / 20));
        const QImage mid = grab(*fixture);
        QVERIFY2(changed_pixels(blank, mid) > 50, qPrintable(QString::number(static_cast<int>(tool))));
        QTest::mouseRelease(&fixture->window, Qt::LeftButton, Qt::NoModifier, bottom);
    }
}

void CanvasTests::triangulation_covers_concave_polygons()
{
    const std::vector<std::vector<InkPoint>> shapes = {
        polygon({QPointF(0, 0), QPointF(40, 0), QPointF(40, 10), QPointF(10, 10), QPointF(10, 40), QPointF(0, 40)}),
        star(7, 60, 22),
        polygon({QPointF(0, 0), QPointF(50, 0), QPointF(50, 30), QPointF(40, 30), QPointF(40, 8), QPointF(30, 8),
            QPointF(30, 30), QPointF(20, 30), QPointF(20, 8), QPointF(10, 8), QPointF(10, 30), QPointF(0, 30)}),
        polygon({QPointF(0, 0), QPointF(0, 40), QPointF(10, 40), QPointF(10, 10), QPointF(40, 10), QPointF(40, 0)}),
        polygon({QPointF(0, 0), QPointF(20, 0), QPointF(40, 0), QPointF(40, 40), QPointF(0, 40)})};
    for (const std::vector<InkPoint>& shape : shapes) {
        const std::vector<InkVertex> triangles = triangulate_polygon(shape);
        QCOMPARE(triangles.size() % 3, 0u);
        QVERIFY(triangles.size() <= (shape.size() - 2) * 3);
        const double expected = polygon_area(shape);
        QVERIFY2(std::abs(triangles_area(triangles) - expected) < expected * 1e-6,
            qPrintable(QString("%1 vs %2").arg(triangles_area(triangles)).arg(expected)));
    }
    QVERIFY(triangulate_polygon(polygon({QPointF(0, 0), QPointF(5, 5)})).empty());
    Stroke fill = fill_square(1, QRectF(10, 10, 20, 20), 0xff000000);
    QCOMPARE(tessellate_stroke(fill).size(), 6u);
}

void CanvasTests::canvas_hold_snaps_shape()
{
    auto fixture = make_fixture(blank_document(1));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    const std::vector<QPoint> path = rect_path(canvas, QRectF(100, 100, 160, 110), 12);
    const std::optional<RecognizedShape> expected = recognize_shape(page_points(canvas, path));
    QVERIFY(expected);
    QCOMPARE(expected->kind, ShapeKind::Rectangle);
    QTest::mousePress(&fixture->window, Qt::LeftButton, Qt::NoModifier, path.front());
    for (std::size_t i = 1; i < path.size(); ++i)
        QTest::mouseMove(&fixture->window, path[i]);
    QTest::qWait(600);
    grab(*fixture);
    QCOMPARE(empty_geometry_nodes(canvas), 0);
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 0u);
    QTest::mouseMove(&fixture->window, path.back() + QPoint(40, 40));
    QTest::mouseRelease(&fixture->window, Qt::LeftButton, Qt::NoModifier, path.back() + QPoint(40, 40));
    const auto& strokes = fixture->store.document().pages[0].strokes;
    QCOMPARE(strokes.size(), 1u);
    QCOMPARE(strokes[0].kind, StrokeKind::Pen);
    QVERIFY(strokes[0].shape);
    QCOMPARE(strokes[0].shape->kind, ShapeKind::Rectangle);
    QCOMPARE(strokes[0].points.size(), expected->points.size());
    for (std::size_t i = 0; i < expected->points.size(); ++i)
        QVERIFY(std::abs(strokes[0].points[i].x - expected->points[i].x) < 1e-3f
            && std::abs(strokes[0].points[i].y - expected->points[i].y) < 1e-3f);
    grab(*fixture);
    QCOMPARE(empty_geometry_nodes(canvas), 0);
}

void CanvasTests::canvas_no_hold_keeps_raw_stroke()
{
    auto fixture = make_fixture(blank_document(1));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    const std::vector<QPoint> path = rect_path(canvas, QRectF(100, 100, 160, 110), 12);
    drag_mouse(&fixture->window, path);
    const auto& strokes = fixture->store.document().pages[0].strokes;
    QCOMPARE(strokes.size(), 1u);
    QCOMPARE(strokes[0].points.size(), path.size());
    const std::vector<InkPoint> raw = page_points(canvas, path);
    QVERIFY(std::abs(strokes[0].points[5].x - raw[5].x) < 1e-3f);
}

void CanvasTests::canvas_scribble_fills_closed_stroke()
{
    Document document = blank_document(1);
    document.pages[0].strokes = {circle_stroke(1, QPointF(220, 220), 70)};
    document.next_stroke_id = 2;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_color(QColor(0x1f, 0x5f, 0xd6));
    std::vector<QPoint> path;
    for (int pass = 0; pass < 10; ++pass) {
        const QPointF from(pass % 2 == 0 ? 180 : 260, 190 + pass * 6);
        const QPointF to(pass % 2 == 0 ? 260 : 180, 196 + pass * 6);
        for (int i = 0; i < 8; ++i)
            path.push_back(item_point(canvas, 0, from + (to - from) * (i / 8.0)));
    }
    drag_mouse_and_hold(&fixture->window, path, 600);
    const auto& strokes = fixture->store.document().pages[0].strokes;
    QCOMPARE(strokes.size(), 2u);
    const auto fill = std::find_if(strokes.begin(), strokes.end(), [](const Stroke& stroke) { return stroke.kind == StrokeKind::Fill; });
    QVERIFY(fill != strokes.end());
    QVERIFY(std::any_of(strokes.begin(), strokes.end(), [](const Stroke& stroke) { return stroke.id == 1; }));
    QCOMPARE(fill->argb & 0x00ffffffU, 0x1f5fd6U);
    QVERIFY(polygon_area(fill->points) > 3.14 * 60 * 60);
    grab(*fixture);
    QCOMPARE(empty_geometry_nodes(canvas), 0);
    fixture->store.undo();
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
}

void CanvasTests::canvas_rect_lasso_selects()
{
    Document document = blank_document(1);
    document.pages[0].strokes = {wavy_stroke(1, 30, QPointF(100, 100)), wavy_stroke(2, 30, QPointF(100, 300))};
    document.next_stroke_id = 3;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    QSignalSpy mode_spy(canvas, &InkCanvas::lassoModeChanged);
    canvas->set_lasso_mode(1);
    QCOMPARE(mode_spy.count(), 1);
    const QPoint start = item_point(canvas, 0, QPointF(80, 80));
    const QPoint end = item_point(canvas, 0, QPointF(160, 130));
    drag_mouse(&fixture->window, {start, (start + end) / 2, end});
    QVERIFY(canvas->has_selection());
    const QRectF rect = canvas->selection_rect();
    const QPoint inside = item_point(canvas, 0, QPointF(118, 100));
    QVERIFY(rect.contains(inside));
    QVERIFY(!rect.contains(item_point(canvas, 0, QPointF(118, 300))));
    canvas->deleteSelection();
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
    QCOMPARE(fixture->store.document().pages[0].strokes[0].id, 2u);
}

void CanvasTests::canvas_duplicate_selection_is_one_undo_step()
{
    Document document = blank_document(1);
    document.pages[0].strokes = {wavy_stroke(1, 30, QPointF(100, 100)), wavy_stroke(2, 30, QPointF(100, 300))};
    document.next_stroke_id = 3;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    canvas->set_lasso_mode(1);
    drag_mouse(&fixture->window, {item_point(canvas, 0, QPointF(80, 80)), item_point(canvas, 0, QPointF(160, 130))});
    QVERIFY(canvas->has_selection());
    const QRectF before = canvas->selection_rect();
    canvas->duplicateSelection();
    const auto& strokes = fixture->store.document().pages[0].strokes;
    QCOMPARE(strokes.size(), 3u);
    const Stroke& copy = strokes.back();
    QVERIFY(copy.id != 1 && copy.id != 2);
    QVERIFY(std::abs(copy.points[0].x - strokes[0].points[0].x - 12.0f) < 1e-3f);
    QVERIFY(canvas->has_selection());
    QVERIFY(std::abs(canvas->selection_rect().x() - before.x() - 12 * canvas->zoom()) < 0.5);
    grab(*fixture);
    QCOMPARE(empty_geometry_nodes(canvas), 0);
    fixture->store.undo();
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 2u);
    QVERIFY(!fixture->store.can_undo());
    QVERIFY(!canvas->has_selection());
}

void CanvasTests::canvas_selection_rect_follows_view()
{
    Document document = blank_document(2);
    document.pages[0].strokes = {wavy_stroke(1, 30, QPointF(100, 100))};
    document.next_stroke_id = 2;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    canvas->set_lasso_mode(1);
    QSignalSpy spy(canvas, &InkCanvas::selectionRectChanged);
    drag_mouse(&fixture->window, {item_point(canvas, 0, QPointF(80, 80)), item_point(canvas, 0, QPointF(160, 130))});
    QVERIFY(spy.count() >= 1);
    const QRectF selected = canvas->selection_rect();
    QVERIFY(!selected.isEmpty());
    const QPoint grab = item_point(canvas, 0, QPointF(118, 100));
    QTest::mousePress(&fixture->window, Qt::LeftButton, Qt::NoModifier, grab);
    QTest::mouseMove(&fixture->window, grab + QPoint(20, 10));
    QTest::mouseMove(&fixture->window, grab + QPoint(40, 20));
    QVERIFY(std::abs(canvas->selection_rect().x() - selected.x() - 40) < 0.5);
    QTest::mouseRelease(&fixture->window, Qt::LeftButton, Qt::NoModifier, grab + QPoint(40, 20));
    const QRectF moved = canvas->selection_rect();
    QVERIFY(std::abs(moved.y() - selected.y() - 20) < 0.5);
    canvas->set_content_y(canvas->content_y() + 50);
    QVERIFY(std::abs(canvas->selection_rect().y() - (moved.y() - 50)) < 0.5);
    const QRectF scrolled = canvas->selection_rect();
    canvas->zoomBy(2.0, QPointF(0, 0));
    QVERIFY(canvas->selection_rect().width() > scrolled.width() * 1.5);
    canvas->clearSelection();
    QVERIFY(canvas->selection_rect().isEmpty());
}

void CanvasTests::canvas_fill_renders_pixels()
{
    Document document = blank_document(1);
    document.pages[0].strokes = {fill_square(1, QRectF(100, 100, 120, 80), 0xff000000),
        wavy_stroke(2, 40, QPointF(90, 300), StrokeKind::Highlighter)};
    document.next_stroke_id = 3;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    const QImage image = grab(*fixture);
    QCOMPARE(empty_geometry_nodes(canvas), 0);
    const auto device_pixel = [&](QPointF page_point) {
        return (QPointF(item_point(canvas, 0, page_point)) * image.devicePixelRatio()).toPoint();
    };
    QVERIFY(qGray(image.pixel(device_pixel(QPointF(160, 140)))) < 40);
    QVERIFY(qGray(image.pixel(device_pixel(QPointF(240, 140)))) > 200);
    QVERIFY(qGray(image.pixel(device_pixel(QPointF(160, 95)))) > 200);
}

void CanvasTests::benchmark_tessellation()
{
    const Stroke stroke = wavy_stroke(1, 400, QPointF(10, 10));
    const TessStyle style = style_of(stroke);
    QElapsedTimer timer;
    timer.start();
    constexpr int rounds = 200;
    std::size_t vertex_count = 0;
    for (int round = 0; round < rounds; ++round) {
        TessTail tail;
        for (const InkPoint& point : stroke.points) {
            const TessStep step = tessellate_append(tail, point, style);
            tail = step.tail;
            vertex_count += step.vertices.size() + tessellate_cap(tail, style).size();
        }
    }
    const double append_us = timer.nsecsElapsed() / 1000.0 / (rounds * stroke.points.size());
    timer.restart();
    const std::vector<Stroke> strokes = page_strokes(2000);
    std::size_t page_vertices = 0;
    for (const Stroke& each : strokes)
        page_vertices += tessellate_stroke(each).size();
    const double page_ms = timer.nsecsElapsed() / 1e6;
    qInfo("append+cap per point: %.3f us; full page tessellation of 2000 strokes x 80 points: %.1f ms (%zu vertices)",
        append_us, page_ms, page_vertices);
    QVERIFY(vertex_count > 0);
    QVERIFY(append_us < 50);
}

void CanvasTests::benchmark_page_render()
{
    Document document = blank_document(1);
    document.pages[0].strokes = page_strokes(2000);
    document.next_stroke_id = 2001;
    QElapsedTimer timer;
    timer.start();
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    grab(*fixture);
    const double first_ms = timer.nsecsElapsed() / 1e6;
    timer.restart();
    fixture->store.add_stroke_inplace(0, wavy_stroke(0, 80, QPointF(200, 400)));
    grab(*fixture);
    const double add_ms = timer.nsecsElapsed() / 1e6;
    timer.restart();
    grab(*fixture);
    const double idle_ms = timer.nsecsElapsed() / 1e6;
    qInfo("offscreen frame with 2000 strokes: first build %.1f ms, after add_stroke %.1f ms, unchanged %.1f ms",
        first_ms, add_ms, idle_ms);
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 2001u);
}

void CanvasTests::canvas_tap_selects_stroke()
{
    Document document = blank_document(1);
    document.pages[0].strokes = {wavy_stroke(1, 30, QPointF(100, 100)), wavy_stroke(2, 30, QPointF(100, 300))};
    document.next_stroke_id = 3;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    const InkPoint on_second = fixture->store.document().pages[0].strokes[1].points[12];
    tap_mouse(&fixture->window, item_of(canvas, QPointF(on_second.x, on_second.y + 2)));
    QVERIFY(canvas->has_selection());
    saved(grab(*fixture), QStringLiteral("tap_selected_stroke"));
    tap_mouse(&fixture->window, item_of(canvas, QPointF(400, 600)));
    QVERIFY(!canvas->has_selection());
    const QPointingDevice pen("pen", 9003, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    const InkPoint on_first = fixture->store.document().pages[0].strokes[0].points[8];
    const QPoint pen_point = item_of(canvas, QPointF(on_first.x, on_first.y));
    tablet_drag(&fixture->window, &pen, {pen_point, pen_point + QPoint(1, 0)}, 0.5);
    QVERIFY(canvas->has_selection());
    canvas->deleteSelection();
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
    QCOMPARE(fixture->store.document().pages[0].strokes[0].id, 2u);
}

void CanvasTests::canvas_rectangle_handle_keeps_rectangle()
{
    const std::vector<QPointF> corners = {QPointF(150, 150), QPointF(300, 150), QPointF(300, 250), QPointF(150, 250)};
    auto fixture = make_fixture(shape_document({shape_stroke(1, ShapeKind::Rectangle, corners)}));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    tap_mouse(&fixture->window, item_of(canvas, QPointF(225, 151)));
    QVERIFY(canvas->has_selection());
    const QImage selected = saved(grab(*fixture), QStringLiteral("rectangle_handles"));
    const ShapeGeometry before = *stroke_with_id(fixture->store, 1).shape;
    const QPointF handle = nearest_to(shape_handles(before), QPointF(300, 250));
    const QColor accent = canvas->accent_color();
    const QColor drawn = selected.pixelColor(item_of(canvas, handle));
    QVERIFY2(std::abs(drawn.red() - accent.red()) + std::abs(drawn.green() - accent.green()) + std::abs(drawn.blue() - accent.blue()) < 30,
        qPrintable(drawn.name()));
    const QPoint start = item_of(canvas, handle);
    const QPoint end = start + QPoint(40, 30);
    QTest::mousePress(&fixture->window, Qt::LeftButton, Qt::NoModifier, start);
    for (const QPoint& point : straight_path(start, end, 6))
        QTest::mouseMove(&fixture->window, point);
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
    saved(grab(*fixture), QStringLiteral("rectangle_handle_drag_preview"));
    QTest::mouseRelease(&fixture->window, Qt::LeftButton, Qt::NoModifier, end);
    const Stroke& after = stroke_with_id(fixture->store, 1);
    QVERIFY(after.shape);
    QVERIFY(is_rectangle(*after.shape));
    const QPointF target = canvas->item_to_page(0, QPointF(end) - QPointF(start) + QPointF(item_of(canvas, handle)))
        + handle - canvas->item_to_page(0, QPointF(item_of(canvas, handle)));
    QVERIFY(QLineF(nearest_to(after.shape->anchors, target), target).length() < 1.0);
    QVERIFY(nearest_to(after.shape->anchors, QPointF(150, 150)) == QPointF(150, 150));
    QCOMPARE(after.points.size(), shape_points(*after.shape, 0.8f).size());
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
    QVERIFY(canvas->has_selection());
    fixture->store.undo();
    QVERIFY(stroke_with_id(fixture->store, 1).shape->anchors == before.anchors);
    QVERIFY(!fixture->store.can_undo());
}

void CanvasTests::canvas_ellipse_handle_resizes()
{
    auto fixture = make_fixture(shape_document(
        {shape_stroke(1, ShapeKind::Ellipse, {QPointF(250, 300), QPointF(330, 300), QPointF(250, 350)})}));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    tap_mouse(&fixture->window, item_of(canvas, QPointF(331, 300)));
    QVERIFY(canvas->has_selection());
    saved(grab(*fixture), QStringLiteral("ellipse_handles"));
    const QRectF before = stroke_bounds(stroke_with_id(fixture->store, 1));
    const QPointF handle = nearest_to(shape_handles(*stroke_with_id(fixture->store, 1).shape), QPointF(400, 300));
    const QPoint start = item_of(canvas, handle);
    drag_mouse(&fixture->window, straight_path(start, start + QPoint(40, 0), 5));
    const Stroke& after = stroke_with_id(fixture->store, 1);
    QVERIFY(after.shape);
    QCOMPARE(after.shape->kind, ShapeKind::Ellipse);
    const QRectF resized = stroke_bounds(after);
    QVERIFY2(resized.width() > before.width() + 20 / canvas->zoom() - 1, qPrintable(QString::number(resized.width())));
    QVERIFY(std::abs(resized.height() - before.height()) < 2.0);
    fixture->store.undo();
    QVERIFY(std::abs(stroke_bounds(stroke_with_id(fixture->store, 1)).width() - before.width()) < 1e-3);
    QVERIFY(!fixture->store.can_undo());
}

void CanvasTests::canvas_line_endpoint_drag()
{
    auto fixture = make_fixture(shape_document({shape_stroke(1, ShapeKind::Line, {QPointF(100, 500), QPointF(300, 520)})}));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    tap_mouse(&fixture->window, item_of(canvas, QPointF(200, 510)));
    QVERIFY(canvas->has_selection());
    const QPointF handle = nearest_to(shape_handles(*stroke_with_id(fixture->store, 1).shape), QPointF(300, 520));
    QVERIFY(QLineF(handle, QPointF(300, 520)).length() < 1.0);
    const QPoint start = item_of(canvas, handle);
    const QPoint end = start + QPoint(30, -40);
    drag_mouse(&fixture->window, straight_path(start, end, 5));
    const Stroke& after = stroke_with_id(fixture->store, 1);
    QVERIFY(after.shape);
    QCOMPARE(after.shape->kind, ShapeKind::Line);
    const QPointF target = QPointF(300, 520) + (canvas->item_to_page(0, QPointF(end)) - canvas->item_to_page(0, QPointF(start)));
    QVERIFY(QLineF(nearest_to(after.shape->anchors, target), target).length() < 0.5);
    QVERIFY(QLineF(nearest_to(after.shape->anchors, QPointF(100, 500)), QPointF(100, 500)).length() < 1e-3);
    QVERIFY(QLineF(QPointF(after.points.back().x, after.points.back().y), target).length() < 0.5
        || QLineF(QPointF(after.points.front().x, after.points.front().y), target).length() < 0.5);
    fixture->store.undo();
    QVERIFY(!fixture->store.can_undo());
}

void CanvasTests::canvas_corner_handles_scale_selection()
{
    Document document = blank_document(1);
    document.pages[0].strokes = {wavy_stroke(1, 30, QPointF(100, 100)), wavy_stroke(2, 30, QPointF(100, 200))};
    document.next_stroke_id = 3;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    canvas->set_lasso_mode(1);
    drag_mouse(&fixture->window, {item_of(canvas, QPointF(80, 80)), item_of(canvas, QPointF(160, 230))});
    QVERIFY(canvas->has_selection());
    saved(grab(*fixture), QStringLiteral("selection_corner_handles"));
    const auto bounds_now = [&] { return selection_bounds(fixture->store.document().pages[0].strokes, {1, 2}); };
    const QRectF before = bounds_now();
    const double pad = 4.0 / canvas->zoom();
    const QPoint corner = item_of(canvas, before.bottomRight() + QPointF(pad, pad));
    drag_mouse(&fixture->window, straight_path(corner, corner + QPoint(60, 0), 6));
    const QRectF scaled = bounds_now();
    QVERIFY2(QLineF(scaled.topLeft(), before.topLeft()).length() < 2.0,
        qPrintable(QString("%1,%2 vs %3,%4").arg(scaled.x()).arg(scaled.y()).arg(before.x()).arg(before.y())));
    QVERIFY2(std::abs(scaled.width() - before.width() - 60 / canvas->zoom()) < 3.0, qPrintable(QString::number(scaled.width())));
    QVERIFY(std::abs(scaled.height() - before.height()) < 2.0);
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 2u);
    QVERIFY(canvas->has_selection());
    fixture->store.undo();
    QVERIFY(QLineF(bounds_now().bottomRight(), before.bottomRight()).length() < 1e-3);
    fixture->store.redo();
    const QPointingDevice pen("pen", 9004, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
        QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2);
    const QRectF wide = bounds_now();
    const QPoint pen_corner = item_of(canvas, wide.bottomRight() + QPointF(pad, pad));
    tablet_drag(&fixture->window, &pen, straight_path(pen_corner, pen_corner + QPoint(40, 0), 4), 0.6);
    const QRectF uniform = bounds_now();
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 2u);
    QVERIFY(uniform.width() > wide.width() + 20);
    QVERIFY2(std::abs(uniform.width() / uniform.height() - wide.width() / wide.height()) < 0.02 * wide.width() / wide.height(),
        qPrintable(QString("%1 vs %2").arg(uniform.width() / uniform.height()).arg(wide.width() / wide.height())));

    canvas->set_pen_locks_aspect(false);
    const QPoint free_corner = item_of(canvas, uniform.bottomRight() + QPointF(pad, pad));
    tablet_drag(&fixture->window, &pen, straight_path(free_corner, free_corner + QPoint(40, 0), 4), 0.6);
    const QRectF stretched = bounds_now();
    QVERIFY(stretched.width() > uniform.width() + 20 / canvas->zoom());
    QVERIFY(std::abs(stretched.height() - uniform.height()) < 2.0);

    canvas->set_keep_aspect(true);
    const QPoint locked_corner = item_of(canvas, stretched.bottomRight() + QPointF(pad, pad));
    tablet_drag(&fixture->window, &pen, straight_path(locked_corner, locked_corner + QPoint(40, 0), 4), 0.6);
    const QRectF locked = bounds_now();
    const double ratio = stretched.width() / stretched.height();
    QVERIFY(locked.height() != stretched.height());
    QVERIFY(std::abs(locked.width() / locked.height() - ratio) < 0.02 * ratio);
    QCOMPARE(empty_geometry_nodes(canvas), 0);
}

void CanvasTests::canvas_held_line_snaps_to_rectangle_corner()
{
    const std::vector<QPointF> corners = {QPointF(150, 150), QPointF(300, 150), QPointF(300, 250), QPointF(150, 250)};
    auto fixture = make_fixture(shape_document({shape_stroke(1, ShapeKind::Rectangle, corners)}));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    drag_mouse_and_hold(&fixture->window, straight_path(item_of(canvas, QPointF(304, 254)), item_of(canvas, QPointF(450, 400)), 20), 600);
    const auto& strokes = fixture->store.document().pages[0].strokes;
    QCOMPARE(strokes.size(), 2u);
    QVERIFY(strokes[1].shape);
    QCOMPARE(strokes[1].shape->kind, ShapeKind::Line);
    QVERIFY(QLineF(nearest_to(strokes[1].shape->anchors, QPointF(300, 250)), QPointF(300, 250)).length() < 1e-3);
    QVERIFY(QLineF(nearest_to(strokes[1].shape->anchors, QPointF(450, 400)), QPointF(450, 400)).length() < 5.0);
    saved(grab(*fixture), QStringLiteral("snapped_line"));
}

void CanvasTests::canvas_scribble_fill_meets_crossing_lines()
{
    auto fixture = make_fixture(shape_document(crossing::strokes()));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_pen_width(3);
    for (const crossing::Region& region : crossing::regions()) {
        std::vector<QPoint> scribble;
        const QRectF area = region.scribble_area;
        for (int pass = 0; pass < 10; ++pass) {
            const QPointF from(pass % 2 == 0 ? area.left() : area.right(), area.top() + pass * area.height() / 10);
            const QPointF to(pass % 2 == 0 ? area.right() : area.left(), area.top() + (pass + 1) * area.height() / 10);
            for (int i = 0; i < 8; ++i)
                scribble.push_back(item_of(canvas, from + (to - from) * (i / 8.0)));
        }
        drag_mouse_and_hold(&fixture->window, scribble, 600);
    }
    const auto& strokes = fixture->store.document().pages[0].strokes;
    QCOMPARE(strokes.size(), 6u);
    QCOMPARE(int(std::count_if(strokes.begin(), strokes.end(), [](const Stroke& stroke) { return stroke.kind == StrokeKind::Fill; })), 2);
    const QImage image = saved(grab(*fixture), QStringLiteral("fill_crossing_lines"));
    const QStringList gaps = gaps_between_fill_and_ink(image, canvas, 1.0);
    const QPointF acute = crossing::corners(crossing::regions().front(), 0).back();
    canvas->zoomBy(4.0, QPointF(item_of(canvas, acute)));
    const QImage zoomed = saved(grab(*fixture), QStringLiteral("fill_crossing_lines_zoomed"));
    QVERIFY2(gaps.isEmpty(), qPrintable(gaps.join(QStringLiteral("; "))));
    const QStringList zoomed_gaps = gaps_between_fill_and_ink(zoomed, canvas, 4.0);
    QVERIFY2(zoomed_gaps.isEmpty(), qPrintable(zoomed_gaps.join(QStringLiteral("; "))));
}

void CanvasTests::canvas_scribble_fills_drawn_circle()
{
    auto fixture = make_fixture(blank_document(1));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_pen_width(2);
    drag_mouse_and_hold(&fixture->window, item_path(canvas, circle_path_points(QPointF(250, 300), 80, 48)), 600);
    const auto& strokes = fixture->store.document().pages[0].strokes;
    QCOMPARE(strokes.size(), 1u);
    QVERIFY(strokes[0].shape);
    QCOMPARE(strokes[0].shape->kind, ShapeKind::Ellipse);
    QCOMPARE(strokes[0].kind, StrokeKind::Pen);
    canvas->set_color(QColor(0x1f, 0x5f, 0xd6));
    std::vector<QPoint> scribble;
    for (int pass = 0; pass < 10; ++pass) {
        const QPointF from(pass % 2 == 0 ? 210 : 290, 270 + pass * 6);
        const QPointF to(pass % 2 == 0 ? 290 : 210, 276 + pass * 6);
        for (int i = 0; i < 8; ++i)
            scribble.push_back(item_of(canvas, from + (to - from) * (i / 8.0)));
    }
    QTest::mousePress(&fixture->window, Qt::LeftButton, Qt::NoModifier, scribble.front());
    for (std::size_t i = 1; i < scribble.size(); ++i)
        QTest::mouseMove(&fixture->window, scribble[i]);
    QTest::qWait(600);
    const QImage held = saved(grab(*fixture), QStringLiteral("scribble_fill_flash"));
    QCOMPARE(empty_geometry_nodes(canvas), 0);
    QTest::mouseRelease(&fixture->window, Qt::LeftButton, Qt::NoModifier, scribble.back());
    QCOMPARE(strokes.size(), 2u);
    QCOMPARE(strokes[0].id, 1u);
    QCOMPARE(strokes[1].kind, StrokeKind::Fill);
    QCOMPARE(strokes[1].argb & 0x00ffffffU, 0x1f5fd6U);
    QVERIFY(strokes[1].shape);
    QCOMPARE(strokes[1].shape->kind, ShapeKind::Ellipse);
    QCOMPARE(strokes[1].shape->anchors, strokes[0].shape->anchors);
    QVERIFY2(polygon_area(strokes[1].points) > 0.8 * 3.14159 * 78 * 78, qPrintable(QString::number(polygon_area(strokes[1].points))));
    QVERIFY(polygon_area(strokes[1].points) < 3.14159 * 82 * 82);
    const QImage image = saved(grab(*fixture), QStringLiteral("scribble_fill"));
    const QColor center = image.pixelColor(item_of(canvas, QPointF(250, 300)));
    QVERIFY2(center.blue() > 180 && center.red() < 80, qPrintable(center.name()));
    const QColor near_edge = image.pixelColor(item_of(canvas, QPointF(250, 300 - 70)));
    QVERIFY2(near_edge.blue() > 180 && near_edge.red() < 80, qPrintable(near_edge.name()));
    QVERIFY(qGray(image.pixel(item_of(canvas, QPointF(250, 300 - 95)))) > 240);
    int darkest = 255;
    for (int y = item_of(canvas, QPointF(250, 372)).y(); y <= item_of(canvas, QPointF(250, 388)).y(); ++y)
        darkest = std::min(darkest, qGray(image.pixel(item_of(canvas, QPointF(250, 380)).x(), y)));
    QVERIFY2(darkest < 120, qPrintable(QString::number(darkest)));
    QVERIFY(held.size() == image.size());
    fixture->store.undo();
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
}
