#include "image_tests.h"

#include "documentstore.h"
#include "exporter.h"
#include "inkcanvas.h"
#include "pageimages.h"
#include "shaperecognition.h"
#include "pdfengine.h"
#include "storage.h"
#include "strokegeometry.h"
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QQuickWindow>
#include "gpuwindow.h"
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <cmath>
#include <memory>

namespace {

QImage solid_image(QSize size, QColor color)
{
    QImage image(size, QImage::Format_ARGB32);
    image.fill(color);
    return image;
}

PageImage page_image(std::uint64_t id, QRectF rect, QColor color = Qt::red)
{
    return PageImage {id, rect, encode_png(solid_image(QSize(40, 20), color))};
}

Stroke line_stroke(std::uint64_t id, QPointF from, QPointF to, float width)
{
    Stroke stroke;
    stroke.id = id;
    stroke.width = width;
    for (int i = 0; i <= 20; ++i) {
        const QPointF point = from + (to - from) * (i / 20.0);
        stroke.points.push_back({static_cast<float>(point.x()), static_cast<float>(point.y()), 1.0f});
    }
    return stroke;
}

Document blank_document(int pages)
{
    Document document;
    for (int i = 0; i < pages; ++i)
        document.pages.push_back(Page {});
    return document;
}

bool near(QPointF first, QPointF second, double tolerance)
{
    return std::hypot(first.x() - second.x(), first.y() - second.y()) <= tolerance;
}

bool is_red(QRgb pixel)
{
    return qRed(pixel) > 200 && qGreen(pixel) < 70 && qBlue(pixel) < 70;
}

struct CanvasFixture {
    DocumentStore store;
    std::unique_ptr<GpuWindow> gpu;
    InkCanvas* canvas = nullptr;
};

std::unique_ptr<CanvasFixture> make_fixture(Document document)
{
    auto fixture = std::make_unique<CanvasFixture>();
    fixture->gpu = make_gpu_window(QSize(600, 800));
    if (!fixture->gpu)
        return nullptr;
    fixture->canvas = new InkCanvas(fixture->gpu->window.contentItem());
    fixture->canvas->setSize(QSizeF(600, 800));
    fixture->store.reset_inplace(std::move(document));
    fixture->canvas->set_store(&fixture->store);
    grab_gpu_window(*fixture->gpu);
    return fixture;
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

std::vector<QPoint> straight_path(QPoint from, QPoint to, int steps)
{
    std::vector<QPoint> path;
    for (int i = 0; i <= steps; ++i)
        path.push_back(from + (to - from) * i / steps);
    return path;
}

const PageImage& first_image(const DocumentStore& store)
{
    return store.document().pages[0].images.front();
}

}

void ImageTests::cleanupTestCase()
{
    QGuiApplication::clipboard()->clear();
}

void ImageTests::storage_roundtrips_image()
{
    QTemporaryDir dir;
    Document document = new_notebook(dir.filePath("images.quill"), PageTemplate::Blank);
    document.pages[0].images.push_back(page_image(41, QRectF(10.5, 20.25, 120, 60)));
    document.pages[0].strokes.push_back(line_stroke(3, {0, 0}, {10, 10}, 2));
    QVERIFY(!save_document(document).has_value());
    const std::optional<Document> loaded = load_document(document.sidecar_path);
    QVERIFY(loaded.has_value());
    QCOMPARE(loaded->pages[0].images.size(), 1u);
    const PageImage& image = loaded->pages[0].images.front();
    QCOMPARE(image.id, 41u);
    QCOMPARE(image.rect_pt, QRectF(10.5, 20.25, 120, 60));
    QCOMPARE(image.png, document.pages[0].images.front().png);
    QVERIFY(loaded->next_stroke_id > 41);
    QCOMPARE(decode_png(image.png).pixel(5, 5), QColor(Qt::red).rgba());
}

void ImageTests::storage_loads_files_without_images()
{
    const QByteArray old_file = R"({"format":"quill","version":1,"next_stroke_id":2,"pages":[{"pdf_index":-1,"strokes":[]}]})";
    const std::optional<Document> loaded = deserialize_document(old_file, "old.quill");
    QVERIFY(loaded.has_value());
    QVERIFY(loaded->pages[0].images.empty());
    QVERIFY(!serialize_document(*loaded).contains("images"));
}

void ImageTests::large_images_are_downscaled_and_fitted()
{
    const std::optional<PageImage> placed = page_image_from(solid_image(QSize(5000, 1000), Qt::blue), {300, 400}, {595, 842});
    QVERIFY(placed.has_value());
    const QImage stored = decode_png(placed->png);
    QCOMPARE(stored.size(), QSize(2500, 500));
    QVERIFY(std::abs(placed->rect_pt.width() - 595 * max_image_page_fraction) < 1e-6);
    QVERIFY(std::abs(placed->rect_pt.width() / placed->rect_pt.height() - 5.0) < 1e-6);
    QVERIFY(near(placed->rect_pt.center(), {300, 400}, 1e-6));
    const std::optional<PageImage> small = page_image_from(solid_image(QSize(100, 50), Qt::blue), {10, 10}, {595, 842});
    QCOMPARE(small->rect_pt, QRectF(0, 0, 100, 50));
    QVERIFY(!page_image_from(QImage(), {0, 0}, {595, 842}).has_value());
}

void ImageTests::resize_keeps_aspect_from_opposite_corner()
{
    const QRectF rect(100, 100, 200, 100);
    const QRectF bigger = resized_keeping_aspect(rect, 2, {400, 120}, 8);
    QCOMPARE(bigger.topLeft(), rect.topLeft());
    QCOMPARE(bigger.size(), QSizeF(300, 150));
    const QRectF from_top_left = resized_keeping_aspect(rect, 0, {200, 150}, 8);
    QCOMPARE(from_top_left.bottomRight(), rect.bottomRight());
    QCOMPARE(from_top_left.size(), QSizeF(100, 50));
    const QRectF tiny = resized_keeping_aspect(rect, 2, {0, 0}, 8);
    QCOMPARE(tiny.size(), QSizeF(16, 8));
    QCOMPARE(corner_near(rect, {301, 199}, 3), 2);
    QCOMPARE(corner_near(rect, {200, 150}, 3), -1);
}

void ImageTests::undo_redo_image_commands()
{
    DocumentStore store;
    store.reset_inplace(new_notebook({}, PageTemplate::Blank));
    const std::uint64_t stroke = store.add_stroke_inplace(0, line_stroke(0, {0, 0}, {10, 0}, 2));
    const std::uint64_t id = store.add_image_inplace(0, page_image(0, QRectF(10, 10, 100, 50)));
    QVERIFY(id != 0 && id != stroke);
    store.undo();
    QVERIFY(store.document().pages[0].images.empty());
    store.redo();
    QCOMPARE(first_image(store).id, id);
    store.move_strokes_inplace(0, {id, stroke}, QPointF(5, 7));
    QCOMPARE(first_image(store).rect_pt, QRectF(15, 17, 100, 50));
    QCOMPARE(store.document().pages[0].strokes[0].points[0].x, 5.0f);
    store.resize_image_inplace(0, id, QRectF(15, 17, 200, 100));
    QCOMPARE(first_image(store).rect_pt, QRectF(15, 17, 200, 100));
    store.remove_strokes_inplace(0, {id});
    QVERIFY(store.document().pages[0].images.empty());
    QCOMPARE(store.document().pages[0].strokes.size(), 1u);
    store.undo();
    QCOMPARE(first_image(store).rect_pt, QRectF(15, 17, 200, 100));
    store.undo();
    QCOMPARE(first_image(store).rect_pt, QRectF(15, 17, 100, 50));
    store.undo();
    QCOMPARE(first_image(store).rect_pt, QRectF(10, 10, 100, 50));
    QCOMPARE(store.document().pages[0].strokes[0].points[0].x, 0.0f);
    store.redo();
    store.redo();
    QCOMPARE(first_image(store).rect_pt, QRectF(15, 17, 200, 100));
    const std::vector<std::uint64_t> copies = store.duplicate_strokes_inplace(0, {id}, QPointF(12, 12));
    QCOMPARE(copies.size(), 1u);
    QCOMPARE(store.document().pages[0].images.size(), 2u);
    QCOMPARE(store.document().pages[0].images[1].rect_pt, QRectF(27, 29, 200, 100));
    QCOMPARE(store.document().pages[0].strokes.size(), 1u);
    store.undo();
    QCOMPARE(store.document().pages[0].images.size(), 1u);
    store.resize_image_inplace(0, id, QRectF(15, 17, 200, 100));
    QVERIFY(store.can_redo());
}

void ImageTests::transform_scales_images_with_strokes_in_one_step()
{
    DocumentStore store;
    store.reset_inplace(new_notebook({}, PageTemplate::Blank));
    const std::uint64_t stroke = store.add_stroke_inplace(0, line_stroke(0, {10, 10}, {110, 10}, 2));
    const std::uint64_t id = store.add_image_inplace(0, page_image(0, QRectF(10, 20, 100, 50)));
    store.transform_strokes_inplace(0, {stroke, id}, QTransform::fromScale(2, 2));
    QCOMPARE(first_image(store).rect_pt, QRectF(20, 40, 200, 100));
    QCOMPARE(store.document().pages[0].strokes[0].points.back().x, 220.0f);
    store.undo();
    QCOMPARE(first_image(store).rect_pt, QRectF(10, 20, 100, 50));
    QCOMPARE(store.document().pages[0].strokes[0].points.back().x, 110.0f);
    store.redo();
    QCOMPARE(first_image(store).rect_pt, QRectF(20, 40, 200, 100));
    store.undo();
    store.transform_strokes_inplace(0, {id}, QTransform::fromTranslate(5, 0));
    QCOMPARE(first_image(store).rect_pt, QRectF(15, 20, 100, 50));
    QCOMPARE(store.document().pages[0].strokes[0].points.back().x, 110.0f);
}

void ImageTests::move_and_duplicate_carry_shapes_and_images()
{
    DocumentStore store;
    store.reset_inplace(new_notebook({}, PageTemplate::Blank));
    Stroke shape = line_stroke(0, {10, 10}, {110, 10}, 2);
    shape.shape = ShapeGeometry {ShapeKind::Line, {QPointF(10, 10), QPointF(110, 10)}};
    const std::uint64_t line = store.add_stroke_inplace(0, shape);
    const std::uint64_t id = store.add_image_inplace(0, page_image(0, QRectF(10, 20, 100, 50)));
    store.move_strokes_inplace(0, {line, id}, QPointF(5, 6));
    QCOMPARE(store.document().pages[0].strokes[0].shape->anchors.front(), QPointF(15, 16));
    QCOMPARE(first_image(store).rect_pt, QRectF(15, 26, 100, 50));
    const std::vector<std::uint64_t> copies = store.duplicate_strokes_inplace(0, {line, id}, QPointF(10, 10));
    QCOMPARE(copies.size(), 2u);
    QCOMPARE(store.document().pages[0].strokes[1].shape->anchors.back(), QPointF(125, 26));
    QCOMPARE(store.document().pages[0].images[1].rect_pt, QRectF(25, 36, 100, 50));
}

void ImageTests::storage_roundtrips_shape_and_image()
{
    QTemporaryDir dir;
    Document document = new_notebook(dir.filePath("both.quill"), PageTemplate::Blank);
    Stroke shape = line_stroke(3, {0, 0}, {10, 10}, 2);
    shape.shape = ShapeGeometry {ShapeKind::Line, {QPointF(0, 0), QPointF(10, 10)}};
    document.pages[0].strokes.push_back(shape);
    document.pages[0].images.push_back(page_image(4, QRectF(1, 2, 30, 40)));
    QVERIFY(!save_document(document).has_value());
    const std::optional<Document> loaded = load_document(document.sidecar_path);
    QVERIFY(loaded.has_value());
    QVERIFY(loaded->pages[0].strokes[0].shape.has_value());
    QCOMPARE(loaded->pages[0].strokes[0].shape->anchors.back(), QPointF(10, 10));
    QCOMPARE(loaded->pages[0].images.front().rect_pt, QRectF(1, 2, 30, 40));
    QCOMPARE(loaded->next_stroke_id, 5u);
}

void ImageTests::export_draws_images_under_ink()
{
    QTemporaryDir dir;
    Document document = new_notebook(dir.filePath("notes.quill"), PageTemplate::Blank);
    document.pages[0].images.push_back(page_image(1, QRectF(100, 200, 200, 100)));
    document.pages[0].strokes.push_back(line_stroke(2, {120, 250}, {280, 250}, 6));
    const QString out = dir.filePath("notes.pdf");
    QVERIFY(!export_pdf(document, out).has_value());
    const QImage page = render_pdf_page(out, 0, 1.0f);
    QVERIFY(!page.isNull());
    QVERIFY(is_red(page.pixel(150, 220)));
    QVERIFY(is_red(page.pixel(290, 290)));
    QVERIFY(qGray(page.pixel(200, 250)) < 60);
    QVERIFY(qGray(page.pixel(95, 220)) > 240);
    QVERIFY(qGray(page.pixel(150, 305)) > 240);
    QVERIFY(qGray(page.pixel(305, 250)) > 240);
    Document annotated;
    annotated.pdf_path = out;
    Page source;
    source.pdf_index = 0;
    source.images.push_back(page_image(5, QRectF(350, 500, 100, 50), Qt::blue));
    annotated.pages.push_back(source);
    const QString second = dir.filePath("notes.annotated.pdf");
    QVERIFY(!export_pdf(annotated, second).has_value());
    const QImage grafted = render_pdf_page(second, 0, 1.0f);
    QVERIFY(is_red(grafted.pixel(150, 220)));
    QVERIFY(qGray(grafted.pixel(200, 250)) < 60);
    const QRgb blue = grafted.pixel(400, 525);
    QVERIFY(qBlue(blue) > 200 && qRed(blue) < 70);
    QVERIFY(qGray(grafted.pixel(400, 560)) > 240);
}

void ImageTests::mime_yields_clipboard_and_file_images()
{
    QMimeData direct;
    direct.setImageData(solid_image(QSize(30, 10), Qt::green));
    QCOMPARE(images_from_mime(direct).size(), 1u);
    QTemporaryDir dir;
    const QString path = dir.filePath("photo.png");
    QVERIFY(solid_image(QSize(12, 8), Qt::blue).save(path));
    QMimeData files;
    files.setUrls({QUrl::fromLocalFile(path), QUrl::fromLocalFile(dir.filePath("notes.txt"))});
    QVERIFY(mime_has_images(files));
    const std::vector<QImage> images = images_from_mime(files);
    QCOMPARE(images.size(), 1u);
    QCOMPARE(images.front().size(), QSize(12, 8));
    QMimeData text;
    text.setText("hello");
    QVERIFY(!mime_has_images(text));
    QVERIFY(images_from_mime(text).empty());
}

void ImageTests::canvas_paste_places_image_under_pointer()
{
    auto fixture = make_fixture(blank_document(2));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    QGuiApplication::clipboard()->setImage(solid_image(QSize(200, 100), Qt::red));
    const QPoint pointer = item_point(canvas, 0, QPointF(300, 400));
    QTest::mouseMove(&fixture->gpu->window, pointer);
    QVERIFY(near(canvas->paste_point(), pointer, 1.0));
    QVERIFY(canvas->pasteImage());
    QCOMPARE(fixture->store.document().pages[0].images.size(), 1u);
    const QRectF rect = first_image(fixture->store).rect_pt;
    QVERIFY(near(rect.center(), QPointF(300, 400), 2.0));
    QCOMPARE(rect.size(), QSizeF(200, 100));
    fixture->store.undo();
    QVERIFY(fixture->store.document().pages[0].images.empty());
    QGuiApplication::clipboard()->setText("not an image");
    QVERIFY(!canvas->pasteImage());
    QVERIFY(!fixture->store.can_undo());
}

void ImageTests::canvas_paste_without_pointer_uses_visible_page()
{
    auto fixture = make_fixture(blank_document(3));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->scrollToPage(1);
    const std::vector<QImage> images {solid_image(QSize(100, 100), Qt::red)};
    const QPointF gap = QPointF(-50, -50);
    QCOMPARE(canvas->insert_images_inplace(images, gap), 1);
    QCOMPARE(fixture->store.document().pages[1].images.size(), 1u);
    QVERIFY(near(fixture->store.document().pages[1].images.front().rect_pt.center(), QPointF(297.5, 421), 1.0));
}

void ImageTests::canvas_tap_selects_moves_resizes_and_deletes_image()
{
    Document document = blank_document(1);
    document.pages[0].images.push_back(page_image(1, QRectF(100, 100, 200, 100)));
    document.next_stroke_id = 2;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    const QPoint tap = item_point(canvas, 0, QPointF(150, 150));
    drag_mouse(&fixture->gpu->window, {tap});
    QVERIFY(canvas->has_selection());
    const double zoom = canvas->zoom();
    const QPoint grab = item_point(canvas, 0, QPointF(200, 150));
    drag_mouse(&fixture->gpu->window, straight_path(grab, grab + QPoint(40, 20), 4));
    const QRectF moved = first_image(fixture->store).rect_pt;
    QVERIFY(near(moved.topLeft(), QPointF(100 + 40 / zoom, 100 + 20 / zoom), 0.5));
    QCOMPARE(moved.size(), QSizeF(200, 100));
    QVERIFY(canvas->has_selection());
    const double frame_margin = canvas->selection_rect().width() - moved.width() * zoom;
    const QPoint corner = item_point(canvas, 0, moved.bottomRight());
    drag_mouse(&fixture->gpu->window, straight_path(corner, corner + QPoint(80, 0), 4));
    const QRectF resized = first_image(fixture->store).rect_pt;
    QVERIFY(near(resized.topLeft(), moved.topLeft(), 1e-6));
    QVERIFY(std::abs(resized.width() - (200 + 80 / zoom)) < 1.0);
    QVERIFY(std::abs(resized.width() / resized.height() - 2.0) < 1e-6);
    QVERIFY(canvas->has_selection());
    QVERIFY(std::abs(canvas->selection_rect().width() - resized.width() * zoom - frame_margin) < 1.0);
    canvas->deleteSelection();
    QVERIFY(fixture->store.document().pages[0].images.empty());
    QVERIFY(!canvas->has_selection());
    fixture->store.undo();
    QCOMPARE(first_image(fixture->store).rect_pt, resized);
    fixture->store.undo();
    QCOMPARE(first_image(fixture->store).rect_pt, moved);
    fixture->store.undo();
    QCOMPARE(first_image(fixture->store).rect_pt, QRectF(100, 100, 200, 100));
    QVERIFY(!fixture->store.can_undo());
}

void ImageTests::canvas_lasso_selects_and_duplicates_images()
{
    Document document = blank_document(1);
    document.pages[0].images.push_back(page_image(1, QRectF(100, 100, 100, 50)));
    document.pages[0].images.push_back(page_image(2, QRectF(100, 400, 100, 50)));
    document.pages[0].strokes.push_back(line_stroke(3, {110, 125}, {190, 125}, 2));
    document.next_stroke_id = 4;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    canvas->set_lasso_mode(1);
    drag_mouse(&fixture->gpu->window, {item_point(canvas, 0, QPointF(80, 80)), item_point(canvas, 0, QPointF(220, 170))});
    QVERIFY(canvas->has_selection());
    canvas->duplicateSelection();
    const Page& page = fixture->store.document().pages[0];
    QCOMPARE(page.images.size(), 3u);
    QCOMPARE(page.strokes.size(), 2u);
    QCOMPARE(page.images.back().rect_pt, QRectF(112, 112, 100, 50));
    fixture->store.undo();
    QCOMPARE(fixture->store.document().pages[0].images.size(), 2u);
    QCOMPARE(fixture->store.document().pages[0].strokes.size(), 1u);
}

void ImageTests::canvas_eraser_leaves_images_alone()
{
    Document document = blank_document(1);
    document.pages[0].images.push_back(page_image(1, QRectF(100, 100, 200, 100)));
    document.pages[0].strokes.push_back(line_stroke(2, {120, 150}, {280, 150}, 2));
    document.next_stroke_id = 3;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Eraser));
    drag_mouse(&fixture->gpu->window, straight_path(item_point(canvas, 0, {200, 90}), item_point(canvas, 0, {200, 210}), 20));
    QVERIFY(fixture->store.document().pages[0].strokes.empty());
    QCOMPARE(fixture->store.document().pages[0].images.size(), 1u);
    drag_mouse(&fixture->gpu->window, straight_path(item_point(canvas, 0, {90, 110}), item_point(canvas, 0, {310, 190}), 20));
    QCOMPARE(fixture->store.document().pages[0].images.size(), 1u);
}

void ImageTests::canvas_renders_image_pixels()
{
    Document document = blank_document(1);
    document.pages[0].images.push_back(page_image(1, QRectF(100, 100, 200, 100)));
    document.next_stroke_id = 2;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    const auto pixel_at = [&](const QImage& image, QPointF page_point) {
        return image.pixel((QPointF(item_point(canvas, 0, page_point)) * image.devicePixelRatio()).toPoint());
    };
    const QImage shown = grab_gpu_window(*fixture->gpu);
    QVERIFY(is_red(pixel_at(shown, {200, 150})));
    QVERIFY(qGray(pixel_at(shown, {200, 220})) > 240);
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    drag_mouse(&fixture->gpu->window, {item_point(canvas, 0, QPointF(150, 150))});
    QVERIFY(canvas->has_selection());
    const QImage selected = grab_gpu_window(*fixture->gpu);
    QVERIFY(is_red(pixel_at(selected, {200, 150})));
    canvas->deleteSelection();
    const QImage removed = grab_gpu_window(*fixture->gpu);
    QVERIFY(qGray(pixel_at(removed, {200, 150})) > 240);
    Document other = blank_document(1);
    other.pages[0].images.push_back(page_image(1, QRectF(100, 100, 200, 100), Qt::blue));
    fixture->store.reset_inplace(std::move(other));
    const QRgb reopened = pixel_at(grab_gpu_window(*fixture->gpu), {200, 150});
    QVERIFY(qBlue(reopened) > 200 && qRed(reopened) < 70);
}

void ImageTests::canvas_corner_resizes_strokes_and_images_together()
{
    Document document = blank_document(1);
    document.pages[0].images.push_back(page_image(1, QRectF(100, 100, 200, 100)));
    document.pages[0].strokes.push_back(line_stroke(2, {100, 250}, {300, 250}, 2));
    document.next_stroke_id = 3;
    auto fixture = make_fixture(std::move(document));
    QVERIFY(fixture);
    InkCanvas* canvas = fixture->canvas;
    canvas->set_tool(static_cast<int>(Tool::Lasso));
    canvas->set_lasso_mode(1);
    drag_mouse(&fixture->gpu->window, {item_point(canvas, 0, QPointF(80, 80)), item_point(canvas, 0, QPointF(320, 270))});
    QVERIFY(canvas->has_selection());
    const double zoom = canvas->zoom();
    const QPoint corner = item_point(canvas, 0, QPointF(301, 251));
    drag_mouse(&fixture->gpu->window, straight_path(corner, corner + QPoint(int(100 * zoom), 0), 6));
    const Page& page = fixture->store.document().pages[0];
    QVERIFY(std::abs(page.images.front().rect_pt.width() - 300) < 3.0);
    QVERIFY(std::abs(page.images.front().rect_pt.width() / page.images.front().rect_pt.height() - 2.0) < 1e-3);
    QVERIFY(near(page.images.front().rect_pt.topLeft(), QPointF(100, 100), 1.0));
    QVERIFY(std::abs(page.strokes.front().points.back().x - 400) < 4.0);
    QVERIFY(is_red(grab_gpu_window(*fixture->gpu).pixel(item_point(canvas, 0, QPointF(350, 200)))));
    fixture->store.undo();
    QCOMPARE(fixture->store.document().pages[0].images.front().rect_pt, QRectF(100, 100, 200, 100));
    QCOMPARE(fixture->store.document().pages[0].strokes.front().points.back().x, 300.0f);
}
