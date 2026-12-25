#include "hostedapp.h"

#include <QQmlComponent>
#include <QQmlContext>

std::unique_ptr<HostedApp> hosted_app(TabsModel& tabs, const QTemporaryDir& dir, PlatformTraits traits, QSize size)
{
    qmlRegisterType<InkCanvas>("Quill", 1, 0, "InkCanvas");
    auto app = std::make_unique<HostedApp>(dir, traits);
    app->sync_folder.set_sync_on_exit_inplace(false);
    HostedApp* raw = app.get();
    QObject::connect(&app->engine, &QQmlEngine::warnings, &app->engine,
        [raw](const QList<QQmlError>& errors) { raw->warnings.append(errors); });
    QQmlContext* context = app->engine.rootContext();
    context->setContextProperty("platform", &app->platform);
    context->setContextProperty("tabs", &tabs);
    context->setContextProperty("backend", tabs.current());
    context->setContextProperty("syncFolder", &app->sync_folder);
    context->setContextProperty("colorMemory", &app->color_memory);
    context->setContextProperty("storageAccess", &app->storage);
    context->setContextProperty("documentShare", &app->document_share);
    QObject* browser = traits.touch_first ? &app->browser : nullptr;
    context->setContextProperty("fileBrowser", browser);
    QObject::connect(&tabs, &TabsModel::currentChanged, &app->engine,
        [context, &tabs] { context->setContextProperty("backend", tabs.current()); });
    QQmlComponent component(&app->engine, QUrl("qrc:/Main.qml"));
    QVariantMap properties { { "visible", false } };
    if (size.isValid())
        properties.insert({ { "width", size.width() }, { "height", size.height() }, { "minimumWidth", 1 } });
    app->root.reset(component.createWithInitialProperties(properties));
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
