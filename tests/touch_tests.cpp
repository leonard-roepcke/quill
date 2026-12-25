#include "touch_tests.h"

#include "hostedapp.h"
#include "storage.h"
#include "strokegeometry.h"
#include "translator.h"
#include <QDirIterator>
#include <QFile>
#include <QQmlComponent>
#include <QQmlContext>
#include <QRegularExpression>
#include <QTest>
#include <algorithm>

namespace {

constexpr qreal finger_px = 44;
constexpr PlatformTraits tablet { true, true, false };

QString write_pages(const QTemporaryDir& dir, const QString& name, int page_count)
{
    Document document = new_notebook(dir.filePath(name), PageTemplate::Lined);
    document.pages.resize(std::size_t(page_count), document.pages[0]);
    Stroke stroke;
    stroke.id = 1;
    stroke.width = 3;
    stroke.points = { { 100, 200, 0.5f }, { 200, 200, 0.5f }, { 300, 200, 0.5f } };
    document.pages[0].strokes.push_back(stroke);
    document.next_stroke_id = 2;
    return save_document(document) ? QString() : document.sidecar_path;
}

BackendPaths paths_in(const QTemporaryDir& dir)
{
    return { dir.filePath("recent.json"), dir.filePath("notebooks") };
}

std::vector<QQuickItem*> visible_buttons(QQuickItem* item)
{
    if (!item->isVisible())
        return {};
    std::vector<QQuickItem*> found;
    if (item->inherits("QQuickAbstractButton"))
        found.push_back(item);
    for (QQuickItem* child : item->childItems())
        for (QQuickItem* button : visible_buttons(child))
            found.push_back(button);
    return found;
}

QString label_of(const QQuickItem* button)
{
    const QString text = button->property("text").toString();
    if (!text.isEmpty())
        return text;
    const QString tip = button->property("tip").toString();
    return tip.isEmpty() ? button->property("title").toString() : tip;
}

QQuickItem* button_named(HostedApp& app, const QString& label)
{
    const auto buttons = visible_buttons(app.gpu->window.contentItem());
    const auto found = std::find_if(buttons.begin(), buttons.end(),
        [&label](const QQuickItem* button) { return label_of(button) == label; });
    return found == buttons.end() ? nullptr : *found;
}

bool press(HostedApp& app, const QString& label)
{
    QQuickItem* button = button_named(app, label);
    if (!button || !button->isEnabled())
        return false;
    const QPointF center = button->mapToScene(QPointF(button->width() / 2, button->height() / 2));
    QTest::mouseClick(&app.gpu->window, Qt::LeftButton, Qt::NoModifier, center.toPoint());
    grab_gpu_window(*app.gpu);
    return true;
}

QStringList target_problems(HostedApp& app)
{
    const QRectF window(QPointF(0, 0), QSizeF(app.gpu->window.size()));
    QStringList problems;
    for (const QQuickItem* button : visible_buttons(app.gpu->window.contentItem())) {
        const QRectF rect = button->mapRectToScene(QRectF(0, 0, button->width(), button->height()));
        if (rect.width() < finger_px || rect.height() < finger_px)
            problems.append(QString("%1 is %2x%3").arg(label_of(button)).arg(rect.width()).arg(rect.height()));
        if (rect.left() < 0 || rect.right() > window.right())
            problems.append(QString("%1 leaves the window at %2").arg(label_of(button)).arg(rect.right()));
    }
    return problems;
}

QQuickItem* item_of_type(QQuickItem* item, const char* type)
{
    if (QString(item->metaObject()->className()).startsWith(type))
        return item;
    for (QQuickItem* child : item->childItems())
        if (QQuickItem* found = item_of_type(child, type))
            return found;
    return nullptr;
}

InkCanvas* shown_canvas(HostedApp& app)
{
    const auto canvases = canvases_below(app.gpu->window.contentItem());
    return canvases.empty() ? nullptr : canvases.front();
}

void tap_page_point(HostedApp& app, QPointF page_point)
{
    InkCanvas* canvas = shown_canvas(app);
    const QPointF content = page_to_content(canvas->page_layout(), 0, canvas->zoom(), page_point);
    const QPointF item = content - QPointF(canvas->content_x(), canvas->content_y());
    QTest::mouseClick(&app.gpu->window, Qt::LeftButton, Qt::NoModifier, canvas->mapToScene(item).toPoint());
}

QStringList qml_files()
{
    QStringList files;
    QDirIterator iterator(":/", { "*.qml" }, QDir::Files);
    while (iterator.hasNext())
        files.append(iterator.next());
    return files;
}

QString file_text(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

bool is_grey(const QColor& color)
{
    return color.red() == color.green() && color.green() == color.blue() && (color.alpha() == 255 || color.alpha() == 0);
}

QVariant evaluated(QQmlEngine* engine, const QString& expression)
{
    QQmlComponent component(engine);
    component.setData(("import QtQuick\nQtObject { property var value: " + expression + " }").toUtf8(), QUrl("qrc:/Probe.qml"));
    const std::unique_ptr<QObject> probe(component.create());
    return probe ? probe->property("value") : QVariant();
}

}

void TouchTests::platform_recognizes_eink_makers()
{
    QVERIFY(is_eink_maker("ONYX", "Onyx"));
    QVERIFY(is_eink_maker("unknown", "BOOX"));
    QVERIFY(!is_eink_maker("samsung", "samsung"));
}

void TouchTests::platform_reads_environment()
{
    qunsetenv("QUILL_EINK");
    qunsetenv("QUILL_TOUCH");
    QVERIFY(!detect_platform().eink && !detect_platform().touch_first && !detect_platform().android);
    qputenv("QUILL_EINK", "1");
    qputenv("QUILL_TOUCH", "0");
    QVERIFY(detect_platform().eink);
    QVERIFY(!detect_platform().touch_first);
    qunsetenv("QUILL_EINK");
    qunsetenv("QUILL_TOUCH");
}

void TouchTests::keyboard_inset_handles_physical_and_logical_pixels()
{
    QCOMPARE(keyboard_inset(QRectF(), 1240, 2), 0.0);
    QCOMPARE(keyboard_inset(QRectF(0, 840, 930, 400), 1240, 2), 400.0);
    QCOMPARE(keyboard_inset(QRectF(0, 1680, 1860, 800), 1240, 2), 400.0);
    QCOMPARE(keyboard_inset(QRectF(0, 840, 930, 400), 840, 1), 0.0);
}

void TouchTests::eink_theme_is_black_and_white_without_motion()
{
    Platform platform(tablet);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty("platform", &platform);
    for (const char* token : { "bg", "surface", "surface2", "ink", "muted", "line", "lineStrong", "accent", "accentHover",
             "accentText", "danger", "success", "warning", "info", "backdrop", "accentSoft", "hover", "activeFill", "activeInk" })
        QVERIFY2(is_grey(evaluated(&engine, QString("Mn.") + token).value<QColor>()), token);
    QCOMPARE(evaluated(&engine, "Mn.fast + Mn.med + Mn.slow").toInt(), 0);
    QCOMPARE(evaluated(&engine, "Mn.brand").value<QColor>(), QColor("#5a6b3a"));
    QVERIFY(evaluated(&engine, "Mn.controlHSm").toInt() >= finger_px);
}

void TouchTests::qml_motion_uses_theme_durations()
{
    static const QRegularExpression duration("duration:\\s*([^;}\\n]+)");
    static const QRegularExpression themed("^[^0-9]*Mn\\.(fast|med|slow)[^0-9]*$");
    QVERIFY(qml_files().size() > 30);
    for (const QString& path : qml_files()) {
        const QString text = file_text(path);
        for (const QRegularExpressionMatch& match : duration.globalMatch(text))
            QVERIFY2(themed.match(match.captured(1)).hasMatch(), qPrintable(path + ": " + match.captured(0)));
        QVERIFY2(!text.contains("PauseAnimation") && !text.contains("SmoothedAnimation") && !text.contains("SpringAnimation"),
            qPrintable(path));
        QVERIFY2(!text.contains("Animation.Infinite") || text.contains("running: !Mn.eink"), qPrintable(path));
    }
}

void TouchTests::swatch_names_tell_colors_apart()
{
    QQmlEngine engine;
    const auto name = [&engine](const char* color) {
        return evaluated(&engine, QString("ColorNames.describe(\"%1\")").arg(color)).toString();
    };
    QStringList pen { name("#111111"), name("#1f5fd6"), name("#d32f2f"), name("#2e8b3e"), name("#5a6b3a") };
    QCOMPARE(pen, (QStringList { "Black", "Blue", "Red", "Green", "Olive" }));
    QStringList marker { name("#ffe14d"), name("#7ce38b"), name("#ff8ad8"), name("#7cc7ff"), name("#5a6b3a") };
    QCOMPARE(marker.removeDuplicates(), 0);
}

void TouchTests::touch_targets_fit_and_are_finger_sized_data()
{
    QTest::addColumn<QSize>("size");
    QTest::newRow("portrait") << QSize(930, 1240);
    QTest::newRow("landscape") << QSize(1240, 930);
    QTest::newRow("split") << QSize(460, 1240);
    QTest::newRow("split landscape") << QSize(460, 930);
}

void TouchTests::touch_targets_fit_and_are_finger_sized()
{
    QFETCH(QSize, size);
    QTemporaryDir dir;
    TabsModel tabs(nullptr, paths_in(dir), {});
    QVERIFY(tabs.open(write_pages(dir, "a.quill", 3)));
    auto app = hosted_app(tabs, dir, tablet, size);
    QVERIFY2(app->gpu, qPrintable(app->error));
    QCOMPARE(target_problems(*app), QStringList());
    for (const char* menu : { "More", "Insert or delete pages (Ctrl+Shift+N)" }) {
        QVERIFY2(press(*app, menu), menu);
        QCOMPARE(target_problems(*app), QStringList());
        QTest::keyClick(&app->gpu->window, Qt::Key_Escape);
    }
    QVERIFY(press(*app, "Lasso"));
    QCOMPARE(target_problems(*app), QStringList());
    QVERIFY(press(*app, "Close document"));
    QCOMPARE(target_problems(*app), QStringList());
    QVERIFY(no_warnings(*app));
}

void TouchTests::german_settings_fit_split_screen()
{
    QTemporaryDir dir;
    QFile language(dir.filePath("language"));
    QVERIFY(language.open(QIODevice::WriteOnly));
    language.write("de\n");
    language.close();
    QVERIFY(QDir(dir.path()).mkpath("notes/.git"));
    Translator translator(language.fileName());
    QCoreApplication::installTranslator(&translator);
    TabsModel tabs(nullptr, paths_in(dir), {});
    auto app = hosted_app(tabs, dir, tablet, QSize(460, 930));
    QVERIFY2(app->gpu, qPrintable(app->error));
    app->sync_folder.setFolder(dir.filePath("notes"));
    QVERIFY(app->sync_folder.is_git());
    QVERIFY(press(*app, "\u00c4ndern"));
    QVERIFY(button_named(*app, "Jetzt synchronisieren"));
    QCOMPARE(target_problems(*app), QStringList());
}

void TouchTests::every_feature_has_a_touch_control()
{
    QTemporaryDir dir;
    TabsModel tabs(nullptr, paths_in(dir), {});
    QVERIFY(tabs.open(write_pages(dir, "a.quill", 3)));
    auto app = hosted_app(tabs, dir, tablet, QSize(460, 1240));
    QVERIFY2(app->gpu, qPrintable(app->error));
    for (const char* label : { "Pen", "Highlighter", "Eraser", "Lasso", "Laser pointer", "Undo", "Redo", "Previous page",
             "Next page", "Insert or delete pages (Ctrl+Shift+N)", "Close document", "New tab" })
        QVERIFY2(button_named(*app, label), label);
    QVERIFY(press(*app, "More"));
    for (const char* label : { "Zoom in", "Zoom out", "Fit width", "Open PDF or notebook", "Paste image", "Export PDF",
             "Notes folder…", "Help" })
        QVERIFY2(button_named(*app, label), label);
    const qreal zoom = shown_canvas(*app)->zoom();
    QVERIFY(press(*app, "Zoom in"));
    QVERIFY(shown_canvas(*app)->zoom() > zoom);
    QVERIFY(press(*app, "Fit width"));
    QCOMPARE(shown_canvas(*app)->zoom(), zoom);
    QVERIFY(press(*app, "a"));
    for (const char* label : { "Move left", "Move right", "Close tab" })
        QVERIFY2(button_named(*app, label), label);
    QVERIFY(no_warnings(*app));
}

void TouchTests::back_closes_popup_then_selection_then_document()
{
    QTemporaryDir dir;
    TabsModel tabs(nullptr, paths_in(dir), {});
    const QString path = write_pages(dir, "a.quill", 1);
    QVERIFY(tabs.open(path));
    auto app = hosted_app(tabs, dir, tablet, QSize(930, 1240));
    QVERIFY2(app->gpu, qPrintable(app->error));
    QQuickWindow* window = &app->gpu->window;
    QVERIFY(press(*app, "Lasso"));
    tap_page_point(*app, QPointF(200, 200));
    QVERIFY(shown_canvas(*app)->has_selection());
    QVERIFY(press(*app, "More"));
    QVERIFY(button_named(*app, "Export PDF"));

    QTest::keyClick(window, Qt::Key_Back);
    QVERIFY(!button_named(*app, "Export PDF"));
    QVERIFY(shown_canvas(*app)->has_selection());
    QTest::keyClick(window, Qt::Key_Back);
    QVERIFY(!shown_canvas(*app)->has_selection());
    tabs.current()->store()->set_autosave_delay_inplace(600000);
    tabs.current()->store()->insertBlankPage(0, 0);
    QTest::keyClick(window, Qt::Key_Back);
    QVERIFY(!tabs.current()->has_document());
    QCOMPARE(load_document(path)->pages.size(), std::size_t(2));
    QVERIFY(!app->root->property("canGoBack").toBool());
    QVERIFY(no_warnings(*app));
}

void TouchTests::back_closes_file_browser_first()
{
    QTemporaryDir dir;
    TabsModel tabs(nullptr, paths_in(dir), {});
    QVERIFY(tabs.open(write_pages(dir, "a.quill", 1)));
    auto app = hosted_app(tabs, dir, tablet, QSize(460, 930));
    QVERIFY2(app->gpu, qPrintable(app->error));
    QVERIFY(press(*app, "More"));
    QVERIFY(press(*app, "Insert image"));
    QVERIFY(app->browser.active());
    app->browser.cancel();
    app->browser.save_notebook_inplace(dir.path(), "a.quill");
    app->browser.save();
    QVERIFY(app->browser.overwriting());
    QTest::keyClick(&app->gpu->window, Qt::Key_Back);
    QVERIFY(!app->browser.overwriting() && app->browser.active());
    QCOMPARE(target_problems(*app), QStringList());
    QTest::keyClick(&app->gpu->window, Qt::Key_Back);
    QVERIFY(!app->browser.active());
    QVERIFY(tabs.current()->has_document());
    QVERIFY(no_warnings(*app));
}

void TouchTests::aspect_toggle_drives_canvas()
{
    QTemporaryDir dir;
    TabsModel tabs(nullptr, paths_in(dir), {});
    QVERIFY(tabs.open(write_pages(dir, "a.quill", 1)));
    auto app = hosted_app(tabs, dir, tablet, QSize(460, 930));
    QVERIFY2(app->gpu, qPrintable(app->error));
    QVERIFY(press(*app, "Lasso"));
    tap_page_point(*app, QPointF(200, 200));
    InkCanvas* canvas = shown_canvas(*app);
    QVERIFY(canvas->has_selection());
    QVERIFY(canvas->keep_aspect() && !canvas->pen_locks_aspect());
    QCOMPARE(target_problems(*app), QStringList());
    QVERIFY(press(*app, "Keep proportions"));
    QVERIFY(!canvas->keep_aspect());
    QVERIFY(canvas->has_selection());
    save_grab(*app->gpu, "touch-aspect.png");
    QVERIFY(press(*app, "Keep proportions"));
    QVERIFY(canvas->keep_aspect());
    QVERIFY(no_warnings(*app));
}

void TouchTests::page_buttons_jump_between_pages()
{
    QTemporaryDir dir;
    TabsModel tabs(nullptr, paths_in(dir), {});
    QVERIFY(tabs.open(write_pages(dir, "a.quill", 4)));
    auto app = hosted_app(tabs, dir, tablet, QSize(930, 1240));
    QVERIFY2(app->gpu, qPrintable(app->error));
    InkCanvas* canvas = shown_canvas(*app);
    QVERIFY(!press(*app, "Previous page"));
    for (const int page : { 1, 2, 3 }) {
        QVERIFY(press(*app, "Next page"));
        QCOMPARE(canvas->current_page(), page);
    }
    QVERIFY(!press(*app, "Next page"));
    QVERIFY(press(*app, "Previous page"));
    QCOMPARE(canvas->current_page(), 2);
}

void TouchTests::eink_never_shows_tooltips_and_toasts_leave_quickly()
{
    QTemporaryDir dir;
    TabsModel tabs(nullptr, paths_in(dir), {});
    QVERIFY(tabs.open(write_pages(dir, "a.quill", 1)));
    auto app = hosted_app(tabs, dir, PlatformTraits { true, false, false }, QSize(930, 1240));
    QVERIFY2(app->gpu, qPrintable(app->error));
    for (const QQuickItem* button : visible_buttons(app->gpu->window.contentItem()))
        QVERIFY2(!button->property("hoverEnabled").toBool(), qPrintable(label_of(button)));
    tabs.current()->report("Saved");
    QQuickItem* toast = item_of_type(app->gpu->window.contentItem(), "Toast");
    QVERIFY(toast && toast->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(!toast->isVisible(), 3000);
    tabs.current()->report("Saved again");
    QVERIFY(toast->isVisible());
}
