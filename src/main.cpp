#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStyleHints>
#include <QSurfaceFormat>
#include <QUrl>
#include <memory>

#include "appfonts.h"
#include "backend.h"
#include "cli.h"
#include "colormemory.h"
#include "einkrender.h"
#include "inkcanvas.h"
#include "penoverlay.h"
#include "syncfolder.h"
#include "tabsmodel.h"
#include "translator.h"

#ifdef Q_OS_ANDROID
#include "filepicker.h"
#else
#include "portalfilepicker.h"
#endif

namespace {

#ifdef Q_OS_ANDROID
class StubFilePicker : public FilePicker {
public:
    void open_document() override { emit failed(QStringLiteral("File picker is not available")); }
    void save_notebook(const QString&, const QString&) override { emit failed(QStringLiteral("File picker is not available")); }
};

using PlatformFilePicker = StubFilePicker;
#else
using PlatformFilePicker = PortalFilePicker;
#endif

void configure_rendering()
{
    if (qEnvironmentVariableIsEmpty("QSG_RENDER_LOOP"))
        qputenv("QSG_RENDER_LOOP", "threaded");
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setSwapInterval(1);
    format.setSamples(surface_samples(is_pen_overlay_device()));
    QSurfaceFormat::setDefaultFormat(format);
}

QStringList raw_arguments(int argc, char* argv[])
{
    QStringList arguments;
    for (int i = 0; i < argc; ++i)
        arguments.append(QString::fromLocal8Bit(argv[i]));
    return arguments;
}

void load_fonts()
{
    load_app_fonts();
    QFont font("Outfit");
    font.setPixelSize(15);
    QGuiApplication::setFont(font);
}

void apply_color_scheme_override()
{
    const auto scheme = qEnvironmentVariable("QUILL_COLOR_SCHEME");
    if (scheme == "light")
        QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
    if (scheme == "dark")
        QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
}

int run_headless(int argc, char* argv[], const QStringList& arguments)
{
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);
    app.setApplicationName("quill");
    return run_cli(arguments);
}

int run_gui(int argc, char* argv[], const QString& file)
{
    configure_rendering();
    QGuiApplication app(argc, argv);
    app.setApplicationName("quill");
    app.setApplicationVersion("0.1.0");
    app.setDesktopFileName("quill");
    app.setWindowIcon(QIcon::fromTheme("quill"));
    QQuickStyle::setStyle("Basic");
    load_fonts();
    apply_color_scheme_override();

    Translator translator;
    app.installTranslator(&translator);
    PlatformFilePicker picker;
    SyncFolder sync_folder;
    ColorMemory color_memory;
    TabsModel tabs(&picker);
    tabs.set_sync_folder_inplace(&sync_folder);
    QObject::connect(&color_memory, &ColorMemory::saveFailed, &tabs, [&tabs](const QString& message) { tabs.current()->report(message); });
    tabs.restore_inplace();
    if (!file.isEmpty())
        tabs.open(file);

    const std::unique_ptr<PenOverlay> pen_overlay = make_pen_overlay();
    InkCanvas::set_shared_pen_overlay(pen_overlay.get());
    qmlRegisterType<InkCanvas>("Quill", 1, 0, "InkCanvas");
    qmlRegisterUncreatableType<DocumentStore>("Quill", 1, 0, "DocumentStore", "Owned by the backend");

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    QObject::connect(&app, &QGuiApplication::aboutToQuit, &tabs, &TabsModel::flushAll);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("tabs", &tabs);
    engine.rootContext()->setContextProperty("backend", tabs.current());
    QObject::connect(&tabs, &TabsModel::currentChanged, &engine,
        [&engine, &tabs] { engine.rootContext()->setContextProperty("backend", tabs.current()); });
    engine.rootContext()->setContextProperty("syncFolder", &sync_folder);
    engine.rootContext()->setContextProperty("colorMemory", &color_memory);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    return app.exec();
}

}

int main(int argc, char* argv[])
{
    const QStringList arguments = raw_arguments(argc, argv);
    if (is_headless_command(arguments))
        return run_headless(argc, argv, arguments);
    return run_gui(argc, argv, gui_file_argument(arguments));
}
