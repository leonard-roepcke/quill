#pragma once

#include "colormemory.h"
#include "gpuwindow.h"
#include "inkcanvas.h"
#include "platform.h"
#include "syncfolder.h"
#include "tabsmodel.h"
#include <QQmlApplicationEngine>
#include <QQmlError>
#include <QTemporaryDir>
#include <memory>
#include <vector>

struct HostedApp {
    Platform platform;
    SyncFolder sync_folder;
    ColorMemory color_memory;
    QQmlApplicationEngine engine;
    QList<QQmlError> warnings;
    std::unique_ptr<QObject> root;
    std::unique_ptr<GpuWindow> gpu;
    QString error;

    HostedApp(const QTemporaryDir& dir, PlatformTraits traits)
        : platform(traits)
        , sync_folder(dir.filePath("settings.json"))
        , color_memory(dir.filePath("colors.json"))
    {
    }
};

std::unique_ptr<HostedApp> hosted_app(TabsModel& tabs, const QTemporaryDir& dir, PlatformTraits traits = {}, QSize size = {});
bool no_warnings(const HostedApp& app);
void save_grab(GpuWindow& gpu, const QString& name);
std::vector<InkCanvas*> canvases_below(QQuickItem* item);
