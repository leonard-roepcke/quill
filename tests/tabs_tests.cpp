#include "tabs_tests.h"

#include "coveredregion.h"
#include "gpuwindow.h"
#include "strokegeometry.h"
#include "inkcanvas.h"
#include "shaperecognition.h"
#include "storage.h"
#include "colormemory.h"
#include "syncfolder.h"
#include "tabsmodel.h"
#include <QBuffer>
#include <QFile>
#include <QQmlApplicationEngine>
#include <QQmlComponent>
#include <QQmlError>
#include <QQmlContext>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>
#include <private/qquickitem_p.h>

namespace {

class SavePicker : public FilePicker {
public:
    void open_document() override { }
    void save_notebook(const QString& folder, const QString&) override { asked_folder = folder; }

    QString asked_folder;
};

QByteArray square_pdf(int left)
{
    const QByteArray content = "0 0 0 rg " + QByteArray::number(left) + " 300 100 300 re f\n";
    const QList<QByteArray> objects = { "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Kids [3 0 R] /Count 1 >>",
        "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Contents 4 0 R >>",
        "<< /Length " + QByteArray::number(content.size()) + " >>\nstream\n" + content + "endstream" };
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

QString write_pdf(const QTemporaryDir& dir, const QString& name, int left = 100)
{
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write(square_pdf(left));
    return path;
}

QString write_notebook(const QTemporaryDir& dir, const QString& name)
{
    const QString path = dir.filePath(name);
    return save_document(new_notebook(path, PageTemplate::Blank)) ? QString() : path;
}

BackendPaths test_paths(const QTemporaryDir& dir)
{
    return { dir.filePath("recent.json"), dir.filePath("notebooks") };
}

Stroke test_stroke()
{
    Stroke stroke;
    stroke.width = 1.5f;
    stroke.points = { { 10, 10, 0.5f }, { 40, 30, 0.5f }, { 80, 20, 0.5f } };
    return stroke;
}

std::vector<InkCanvas*> canvases_below(QQuickItem* item)
{
    std::vector<InkCanvas*> found;
    if (auto* canvas = qobject_cast<InkCanvas*>(item))
        found.push_back(canvas);
    for (QQuickItem* child : item->childItems())
        for (InkCanvas* canvas : canvases_below(child))
            found.push_back(canvas);
    return found;
}

int image_nodes_below(QSGNode* node)
{
    int count = dynamic_cast<QSGImageNode*>(node) ? 1 : 0;
    for (QSGNode* child = node->firstChild(); child; child = child->nextSibling())
        count += image_nodes_below(child);
    return count;
}

int image_nodes(InkCanvas* canvas)
{
    QSGNode* root = QQuickItemPrivate::get(canvas)->paintNode;
    return root ? image_nodes_below(root) : 0;
}

int visible_count(const std::vector<InkCanvas*>& canvases)
{
    return int(std::count_if(canvases.begin(), canvases.end(), [](InkCanvas* canvas) { return canvas->isVisible(); }));
}

InkCanvas* canvas_for(const std::vector<InkCanvas*>& canvases, DocumentStore* store)
{
    const auto found = std::find_if(canvases.begin(), canvases.end(),
        [store](InkCanvas* canvas) { return canvas->store() == store; });
    return found == canvases.end() ? nullptr : *found;
}

QPoint scene_point(InkCanvas* canvas, QPointF page_point)
{
    const QPointF content = page_to_content(canvas->page_layout(), 0, canvas->zoom(), page_point);
    return canvas->mapToScene(content - QPointF(canvas->content_x(), canvas->content_y())).toPoint();
}

bool shows_only(GpuWindow& gpu, InkCanvas* shown, const std::vector<InkCanvas*>& canvases)
{
    grab_gpu_window(gpu);
    for (InkCanvas* canvas : canvases)
        if ((canvas == shown) != (image_nodes(canvas) > 0))
            return false;
    return true;
}

bool is_red(QRgb pixel)
{
    return qRed(pixel) > 180 && qGreen(pixel) < 90 && qBlue(pixel) < 90;
}

QByteArray sample_png()
{
    QImage image(160, 90, QImage::Format_ARGB32);
    image.fill(QColor(220, 40, 40));
    for (int y = 30; y < 60; ++y)
        for (int x = 60; x < 100; ++x)
            image.setPixelColor(x, y, QColor(255, 255, 255));
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return png;
}

Stroke shape_stroke(std::uint64_t id, ShapeGeometry shape)
{
    Stroke stroke;
    stroke.id = id;
    stroke.width = 2.0f;
    stroke.argb = 0xff1f5fd6;
    stroke.points = shape_points(shape, 0.6f);
    stroke.shape = std::move(shape);
    return stroke;
}

QString write_sample_notebook(const QTemporaryDir& dir, const QString& name)
{
    Document document = new_notebook(dir.filePath(name), PageTemplate::Lined);
    Page& page = document.pages[0];
    page.strokes.push_back(shape_stroke(1, { ShapeKind::Rectangle, { { 60, 110 }, { 300, 110 }, { 300, 260 }, { 60, 260 } } }));
    page.strokes.push_back(shape_stroke(2, { ShapeKind::Ellipse, { { 450, 190 }, { 520, 190 }, { 450, 145 } } }));
    Stroke ink = test_stroke();
    ink.id = 3;
    ink.points = { { 70, 300, 0.5f }, { 140, 290, 0.7f }, { 220, 305, 0.6f }, { 300, 295, 0.5f } };
    page.strokes.push_back(ink);
    page.images.push_back(PageImage { 4, QRectF(360, 270, 200, 112), sample_png() });
    document.next_stroke_id = 5;
    if (save_document(document))
        return {};
    const QString grab_dir = qEnvironmentVariable("QUILL_GRAB_DIR");
    if (!grab_dir.isEmpty())
        QFile::copy(document.sidecar_path, grab_dir + "/" + name);
    return document.sidecar_path;
}

struct HostedApp {
    SyncFolder sync_folder;
    ColorMemory color_memory;
    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    std::unique_ptr<QObject> root;
    std::unique_ptr<GpuWindow> gpu;
    QString error;

    explicit HostedApp(const QTemporaryDir& dir)
        : sync_folder(dir.filePath("settings.json"))
        , color_memory(dir.filePath("colors.json"))
    {
    }
};

std::unique_ptr<HostedApp> hosted_app(TabsModel& tabs, const QTemporaryDir& dir)
{
    qmlRegisterType<InkCanvas>("Quill", 1, 0, "InkCanvas");
    auto app = std::make_unique<HostedApp>(dir);
    app->sync_folder.set_sync_on_exit_inplace(false);
    HostedApp* raw = app.get();
    QObject::connect(&app->engine, &QQmlEngine::warnings, &app->engine,
        [raw](const QList<QQmlError>& errors) { raw->warnings.append(errors); });
    QQmlContext* context = app->engine.rootContext();
    context->setContextProperty("tabs", &tabs);
    context->setContextProperty("backend", tabs.current());
    context->setContextProperty("syncFolder", &app->sync_folder);
    context->setContextProperty("colorMemory", &app->color_memory);
    QObject::connect(&tabs, &TabsModel::currentChanged, &app->engine,
        [context, &tabs] { context->setContextProperty("backend", tabs.current()); });
    QQmlComponent component(&app->engine, QUrl("qrc:/Main.qml"));
    app->root.reset(component.createWithInitialProperties({ { "visible", false } }));
    auto* app_window = qobject_cast<QQuickWindow*>(app->root.get());
    if (!app_window) {
        app->error = component.errorString();
        return app;
    }
    app->gpu = make_gpu_window(app_window->size());
    if (!app->gpu)
        return app;
    host_window_content_inplace(app_window, &app->gpu->window);
    grab_gpu_window(*app->gpu);
    return app;
}

bool no_warnings(const HostedApp& app)
{
    for (const QQmlError& warning : app.warnings)
        qWarning("%s", qPrintable(warning.toString()));
    return app.warnings.isEmpty();
}

void save_grab(GpuWindow& gpu, const QString& name)
{
    const QString grab_dir = qEnvironmentVariable("QUILL_GRAB_DIR");
    if (!grab_dir.isEmpty())
        grab_gpu_window(gpu).save(grab_dir + "/" + name);
}

QObject* color_menu(QQuickItem* item)
{
    if (!item->isVisible())
        return nullptr;
    if (QString(item->metaObject()->className()).startsWith("ColorButton"))
        for (QObject* child : item->children())
            if (child->inherits("QQuickPopup") && !child->inherits("QQuickToolTip"))
                return child;
    for (QQuickItem* child : item->childItems())
        if (QObject* found = color_menu(child))
            return found;
    return nullptr;
}

}

void TabsTests::session_roundtrips_and_rejects_garbage()
{
    const Session session { { "/a.pdf", "/b.quill" }, 1 };
    const Session parsed = parse_session(serialize_session(session));
    QCOMPARE(parsed.paths, session.paths);
    QCOMPARE(parsed.current, 1);
    QVERIFY(parse_session("not json").paths.isEmpty());
    QCOMPARE(parse_session(R"({"tabs":["/a","",3],"current":7})").paths, QStringList { "/a" });
    QCOMPARE(parse_session(R"({"tabs":["/a","/b"],"current":7})").current, 1);
    QCOMPARE(parse_session(R"({"tabs":["/a"],"current":-2})").current, 0);
    QVERIFY(default_session_path().endsWith("quill/session.json"));
}

void TabsTests::document_key_matches_pdf_and_sidecar()
{
    QTemporaryDir dir;
    const QString pdf = write_pdf(dir, "paper.pdf");
    QCOMPARE(document_key(pdf), document_key(pdf + ".quill"));
    QCOMPARE(document_key(QUrl::fromLocalFile(pdf).toString()), document_key(pdf));
    QVERIFY(document_key(pdf) != document_key(dir.filePath("other.pdf")));
}

void TabsTests::wrapped_index_cycles()
{
    QCOMPARE(wrapped_index(3, 3), 0);
    QCOMPARE(wrapped_index(-1, 3), 2);
    QCOMPARE(wrapped_index(1, 3), 1);
    QCOMPARE(wrapped_index(5, 0), 0);
}

void TabsTests::open_reuses_empty_tab_and_appends()
{
    QTemporaryDir dir;
    const QString first = write_notebook(dir, "a.quill");
    const QString second = write_notebook(dir, "b.quill");
    TabsModel tabs(nullptr, test_paths(dir), {});
    QCOMPARE(tabs.count(), 1);
    QVERIFY(!tabs.current()->has_document());
    QVERIFY(tabs.open(first));
    QCOMPARE(tabs.count(), 1);
    QVERIFY(tabs.open(second));
    QCOMPARE(tabs.count(), 2);
    QCOMPARE(tabs.current_index(), 1);
    QCOMPARE(tabs.current()->document_path(), second);
    QCOMPARE(tabs.data(tabs.index(0), TabsModel::TitleRole).toString(), QString("a"));
    QCOMPARE(tabs.newTab(), 2);
    QCOMPARE(tabs.data(tabs.index(2), TabsModel::HasDocumentRole).toBool(), false);
}

void TabsTests::open_dedupes_to_existing_tab()
{
    QTemporaryDir dir;
    const QString pdf = write_pdf(dir, "paper.pdf");
    const QString notebook = write_notebook(dir, "a.quill");
    TabsModel tabs(nullptr, test_paths(dir), {});
    QVERIFY(tabs.open(pdf));
    QVERIFY(tabs.open(notebook));
    QCOMPARE(tabs.current_index(), 1);
    QVERIFY(tabs.open(QUrl::fromLocalFile(pdf).toString()));
    QCOMPARE(tabs.count(), 2);
    QCOMPARE(tabs.current_index(), 0);
    QCOMPARE(tabs.indexOfPath(notebook), 1);
    QCOMPARE(tabs.indexOfPath(dir.filePath("missing.pdf")), -1);
}

void TabsTests::reopening_an_imported_pdf_switches_to_its_tab()
{
    QTemporaryDir dir;
    const QString outside = write_pdf(dir, "paper.pdf");
    const QString notebook = write_notebook(dir, "a.quill");
    SyncFolder sync(dir.filePath("settings.json"));
    sync.set_sync_on_exit_inplace(false);
    sync.setFolder(dir.filePath("notes"));
    TabsModel tabs(nullptr, test_paths(dir), {});
    tabs.set_sync_folder_inplace(&sync);
    QVERIFY(tabs.open(outside));
    QCOMPARE(tabs.current()->document_path(), dir.filePath("notes/paper.pdf"));
    QVERIFY(tabs.open(notebook));
    QCOMPARE(tabs.current_index(), 1);
    QVERIFY(tabs.open(outside));
    QCOMPARE(tabs.count(), 2);
    QCOMPARE(tabs.current_index(), 0);
}

void TabsTests::backend_open_of_open_file_switches_tab()
{
    QTemporaryDir dir;
    const QString notebook = write_notebook(dir, "a.quill");
    TabsModel tabs(nullptr, test_paths(dir), {});
    QVERIFY(tabs.open(notebook));
    tabs.newTab();
    QCOMPARE(tabs.count(), 2);
    QVERIFY(tabs.current()->open(notebook));
    QCOMPARE(tabs.count(), 1);
    QCOMPARE(tabs.current_index(), 0);
    QCOMPARE(tabs.current()->document_path(), notebook);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void TabsTests::failed_open_drops_new_tab()
{
    QTemporaryDir dir;
    const QString notebook = write_notebook(dir, "a.quill");
    TabsModel tabs(nullptr, test_paths(dir), {});
    QVERIFY(tabs.open(notebook));
    QVERIFY(!tabs.open(dir.filePath("missing.pdf")));
    QCOMPARE(tabs.count(), 1);
    QCOMPARE(tabs.current_index(), 0);
    QVERIFY(!tabs.current()->status_message().isEmpty());
}

void TabsTests::switch_next_previous_and_move()
{
    QTemporaryDir dir;
    TabsModel tabs(nullptr, test_paths(dir), {});
    QVERIFY(tabs.open(write_notebook(dir, "a.quill")));
    QVERIFY(tabs.open(write_notebook(dir, "b.quill")));
    QVERIFY(tabs.open(write_notebook(dir, "c.quill")));
    QCOMPARE(tabs.current_index(), 2);
    tabs.next();
    QCOMPARE(tabs.current_index(), 0);
    tabs.previous();
    QCOMPARE(tabs.current_index(), 2);
    tabs.activate(9);
    QCOMPARE(tabs.current_index(), 2);
    Backend* moved = tabs.current();
    tabs.moveTab(2, 0);
    QCOMPARE(tabs.current_index(), 0);
    QCOMPARE(tabs.current(), moved);
    QCOMPARE(tabs.data(tabs.index(1), TabsModel::TitleRole).toString(), QString("a"));
    tabs.moveTab(0, 2);
    QCOMPARE(tabs.current_index(), 2);
    QCOMPARE(tabs.backendAt(2), moved);
}

void TabsTests::closing_tab_flushes_autosave()
{
    QTemporaryDir dir;
    const QString first = write_notebook(dir, "a.quill");
    const QString second = write_notebook(dir, "b.quill");
    TabsModel tabs(nullptr, test_paths(dir), {});
    QVERIFY(tabs.open(first));
    QVERIFY(tabs.open(second));
    for (int i = 0; i < 2; ++i) {
        tabs.backendAt(i)->store()->set_autosave_delay_inplace(600000);
        tabs.backendAt(i)->store()->add_stroke_inplace(0, test_stroke());
    }
    tabs.closeTab(0);
    QCOMPARE(tabs.count(), 1);
    QCOMPARE(tabs.current()->document_path(), second);
    QCOMPARE(load_document(first)->pages[0].strokes.size(), std::size_t(1));
    tabs.closeCurrent();
    QCOMPARE(tabs.count(), 1);
    QVERIFY(!tabs.current()->has_document());
    QCOMPARE(load_document(second)->pages[0].strokes.size(), std::size_t(1));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void TabsTests::session_restores_tabs()
{
    QTemporaryDir dir;
    const QString session_path = dir.filePath("state/session.json");
    const QString first = write_notebook(dir, "a.quill");
    const QString second = write_pdf(dir, "b.pdf");
    const QString gone = write_notebook(dir, "gone.quill");
    {
        TabsModel tabs(nullptr, test_paths(dir), session_path);
        QVERIFY(tabs.open(first));
        QVERIFY(tabs.open(gone));
        QVERIFY(tabs.open(second));
        tabs.newTab();
        tabs.activate(2);
        QCOMPARE(tabs.session().paths, (QStringList { first, gone, second }));
        QCOMPARE(tabs.session().current, 2);
    }
    QVERIFY(QFile::remove(gone));
    TabsModel restored(nullptr, test_paths(dir), session_path);
    restored.restore_inplace();
    QCOMPARE(restored.count(), 2);
    QCOMPARE(restored.backendAt(0)->document_path(), first);
    QCOMPARE(restored.backendAt(1)->document_path(), second);
    QCOMPARE(restored.current_index(), 1);
}

void TabsTests::three_tabs_show_one_canvas()
{
    QTemporaryDir dir;
    TabsModel tabs(nullptr, test_paths(dir), {});
    QVERIFY(tabs.open(write_pdf(dir, "a.pdf", 50)));
    QVERIFY(tabs.open(write_pdf(dir, "b.pdf", 250)));
    QVERIFY(tabs.open(write_pdf(dir, "c.pdf", 450)));
    auto app = hosted_app(tabs, dir);
    QVERIFY2(app->gpu, qPrintable(app->error));
    GpuWindow& gpu = *app->gpu;
    QQuickWindow* window = &gpu.window;

    const std::vector<InkCanvas*> canvases = canvases_below(window->contentItem());
    QCOMPARE(int(canvases.size()), 3);
    QCOMPARE(visible_count(canvases), 1);
    InkCanvas* shown = canvas_for(canvases, tabs.current()->store());
    QVERIFY(shown && shown->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(shows_only(gpu, shown, canvases), 5000);

    tabs.activate(0);
    QCOMPARE(visible_count(canvases), 1);
    InkCanvas* switched = canvas_for(canvases, tabs.current()->store());
    QVERIFY(switched && switched != shown && switched->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(shows_only(gpu, switched, canvases), 5000);
    const QImage image = grab_gpu_window(gpu);
    QVERIFY(qGray(image.pixel(scene_point(switched, QPointF(100, 400)))) < 60);
    QVERIFY(qGray(image.pixel(scene_point(switched, QPointF(500, 400)))) > 200);
    QCOMPARE(image.pixel(QPoint(400, 2)), image.pixel(QPoint(image.width() - 4, 2)));

    QTest::keyClick(window, Qt::Key_Tab, Qt::ControlModifier);
    QCOMPARE(tabs.current_index(), 1);
    QTest::keyClick(window, Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
    QCOMPARE(tabs.current_index(), 0);
    QTest::keyClick(window, Qt::Key_9, Qt::ControlModifier);
    QCOMPARE(tabs.current_index(), 2);
    QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier);
    QCOMPARE(tabs.count(), 4);
    QTest::keyClick(window, Qt::Key_W, Qt::ControlModifier);
    QCOMPARE(tabs.count(), 3);
    tabs.activate(0);
    QTRY_VERIFY_WITH_TIMEOUT(shows_only(gpu, switched, canvases), 5000);
    QVERIFY(no_warnings(*app));
    save_grab(gpu, "tabs.png");
}

void TabsTests::scrolled_page_never_covers_tab_strip()
{
    QTemporaryDir dir;
    TabsModel tabs(nullptr, test_paths(dir), {});
    QVERIFY(tabs.open(write_pdf(dir, "a.pdf", 50)));
    auto app = hosted_app(tabs, dir);
    QVERIFY2(app->gpu, qPrintable(app->error));
    GpuWindow& gpu = *app->gpu;
    const std::vector<InkCanvas*> canvases = canvases_below(gpu.window.contentItem());
    InkCanvas* shown = canvas_for(canvases, tabs.current()->store());
    QVERIFY(shown);
    QTRY_VERIFY_WITH_TIMEOUT(shows_only(gpu, shown, canvases), 5000);
    const QImage before = grab_gpu_window(gpu);
    const QPoint strip_point(before.width() / 2, 20);
    const QRgb strip_color = before.pixel(strip_point);
    shown->setProperty("contentY", 400.0);
    const QImage after = grab_gpu_window(gpu);
    QCOMPARE(after.pixel(strip_point), strip_color);
    QCOMPARE(after.pixel(QPoint(after.width() / 3, 34)), before.pixel(QPoint(before.width() / 3, 34)));
    QVERIFY(no_warnings(*app));
}

void TabsTests::pen_region_leaves_toolbar_and_popups_free()
{
    QTemporaryDir dir;
    TabsModel tabs(nullptr, test_paths(dir), {});
    QVERIFY(tabs.open(write_notebook(dir, "a.quill")));
    QVERIFY(tabs.open(write_notebook(dir, "b.quill")));
    auto app = hosted_app(tabs, dir);
    QVERIFY2(app->gpu, qPrintable(app->error));
    QQuickItem* root = app->gpu->window.contentItem();
    const InkCanvas* canvas = canvas_for(canvases_below(root), tabs.current()->store());
    QVERIFY(canvas);
    const OverlayRegion region = canvas_region(root, canvas, 1.0);
    QVERIFY(region_is_open(region));
    QCOMPARE(region.active.top(), qRound(canvas->mapToScene(QPointF()).y()));
    QCOMPARE(region.excluded.size(), 1u);
    QVERIFY(region_contains(region, QRectF(region.active).center()));
    QObject* menu = color_menu(root);
    QVERIFY(menu);
    QVERIFY(QMetaObject::invokeMethod(menu, "open"));
    QVERIFY(!region_is_open(canvas_region(root, canvas, 1.0)));
    QVERIFY(QMetaObject::invokeMethod(menu, "close"));
    QTRY_VERIFY(region_is_open(canvas_region(root, canvas, 1.0)));
}

void TabsTests::editor_shows_shape_selection_image_and_color_menu()
{
    QTemporaryDir dir;
    const QString notebook = write_sample_notebook(dir, "Lecture notes.quill");
    TabsModel tabs(nullptr, test_paths(dir), {});
    QVERIFY(tabs.open(write_pdf(dir, "Slides.pdf", 250)));
    QVERIFY(tabs.open(notebook));
    QVERIFY(tabs.open(write_pdf(dir, "Paper.pdf", 50)));
    tabs.activate(1);
    auto app = hosted_app(tabs, dir);
    QVERIFY2(app->gpu, qPrintable(app->error));
    GpuWindow& gpu = *app->gpu;
    QQuickWindow* window = &gpu.window;
    InkCanvas* canvas = canvas_for(canvases_below(window->contentItem()), tabs.current()->store());
    QVERIFY(canvas && canvas->isVisible());
    QTest::qWait(300);

    QTest::keyClick(window, Qt::Key_L);
    QCOMPARE(canvas->tool(), int(Tool::Lasso));
    const QPoint edge = scene_point(canvas, QPointF(300, 200));
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, edge);
    QVERIFY(canvas->has_selection());
    const QImage selected = grab_gpu_window(gpu);
    QVERIFY(is_red(selected.pixel(scene_point(canvas, QPointF(380, 285)))));
    save_grab(gpu, "editor-shape-selected.png");

    QTest::keyClick(window, Qt::Key_Escape);
    QVERIFY(!canvas->has_selection());
    QTest::keyClick(window, Qt::Key_P);
    QCOMPARE(canvas->tool(), int(Tool::Pen));
    QObject* menu = color_menu(window->contentItem());
    QVERIFY(menu);
    QVERIFY(QMetaObject::invokeMethod(menu, "open"));
    QTRY_VERIFY(menu->property("opened").toBool());
    grab_gpu_window(gpu);
    QVERIFY(no_warnings(*app));
    save_grab(gpu, "editor-color-menu.png");
}

void TabsTests::save_dialog_result_goes_to_asking_tab()
{
    QTemporaryDir dir;
    SavePicker picker;
    TabsModel tabs(&picker, { dir.filePath("recent.json"), dir.filePath("notebooks") }, {});
    QVERIFY(tabs.current()->newNotebook(int(PageTemplate::Lined)));
    QCOMPARE(picker.asked_folder, dir.filePath("notebooks"));
    QCOMPARE(tabs.newTab(), 1);
    emit picker.saveSelected(QUrl::fromLocalFile(dir.filePath("here/Notes.quill")));
    QCOMPARE(tabs.backendAt(0)->document_path(), dir.filePath("here/Notes.quill"));
    QVERIFY(!tabs.backendAt(1)->has_document());
}
