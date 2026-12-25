#include <QGuiApplication>
#include <QIcon>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStyleHints>
#include <QSurfaceFormat>
#include <QUrl>

#include "appfonts.h"
#include "backend.h"
#include "cli.h"
#include "colormemory.h"
#include "documentshare.h"
#include "inkcanvas.h"
#include "storageaccess.h"
#include "syncfolder.h"
#include "tabsmodel.h"
#include "translator.h"
#ifdef Q_OS_ANDROID
#include "android/androidfilepicker.h"
#include "android/androidservices.h"
#else
#include "portalfilepicker.h"
#endif

namespace {

void configure_rendering()
{
    if (qEnvironmentVariableIsEmpty("QSG_RENDER_LOOP"))
        qputenv("QSG_RENDER_LOOP", "threaded");
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setSwapInterval(1);
    format.setSamples(4);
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

void restore_tabs_inplace(TabsModel* tabs, StorageAccess* storage)
{
    if (storage->granted()) {
        tabs->restore_inplace();
        return;
    }
    tabs->hold_session_inplace();
    QObject::connect(storage, &StorageAccess::grantedChanged, tabs, &TabsModel::restore_inplace, Qt::SingleShotConnection);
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
#ifdef Q_OS_ANDROID
    FileBrowser browser(android_places());
    AndroidFilePicker picker(&browser);
#else
    PortalFilePicker picker;
#endif
    StorageAccess storage;
    DocumentShare document_share;
    SyncFolder sync_folder;
    ColorMemory color_memory;
    TabsModel tabs(&picker);
    tabs.set_sync_folder_inplace(&sync_folder);
    QObject::connect(&color_memory, &ColorMemory::saveFailed, &tabs, [&tabs](const QString& message) { tabs.current()->report(message); });
    restore_tabs_inplace(&tabs, &storage);
    if (!file.isEmpty())
        tabs.open(file);

#ifdef Q_OS_ANDROID
    AndroidServices services(&tabs, &sync_folder, &storage);
#endif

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
    engine.rootContext()->setContextProperty("storageAccess", &storage);
    engine.rootContext()->setContextProperty("documentShare", &document_share);
#ifdef Q_OS_ANDROID
    engine.rootContext()->setContextProperty("fileBrowser", &browser);
#else
    engine.rootContext()->setContextProperty("fileBrowser", nullptr);
#endif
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
