#include "canvas_tests.h"
#include "core_tests.h"
#include "gesture_tests.h"
#include "image_tests.h"
#include "notes_tests.h"
#include "overlay_tests.h"
#include "pdf_tests.h"
#include "platform_tests.h"
#include "tabs_tests.h"
#include "theme_tests.h"
#include "touch_tests.h"

#include <QGuiApplication>
#include <QQuickWindow>
#include <QTest>
#include <private/qguiapplication_p.h>
#include <qpa/qplatformtheme.h>
#include <qpa/qwindowsysteminterface.h>
#include <algorithm>
#include <memory>
#include <utility>

namespace {

class SchemeTheme : public QPlatformTheme {
public:
    Qt::ColorScheme colorScheme() const override { return m_scheme; }
    void requestColorScheme(Qt::ColorScheme scheme) override
    {
        m_scheme = scheme;
        QWindowSystemInterface::handleThemeChange<QWindowSystemInterface::SynchronousDelivery>();
    }

private:
    Qt::ColorScheme m_scheme = Qt::ColorScheme::Unknown;
};

template <typename Suite>
int run_suite(char* program)
{
    Suite suite;
    char* arguments[] = { program };
    return QTest::qExec(&suite, 1, arguments);
}

void use_surfaceless_gpu_inplace()
{
    for (const char* name : {"DISPLAY", "WAYLAND_DISPLAY", "WAYLAND_SOCKET", "QT_QPA_PLATFORMTHEME"})
        qunsetenv(name);
    qputenv("QT_QPA_PLATFORM", "eglfs");
    qputenv("QT_QPA_EGLFS_INTEGRATION", "none");
    qputenv("QT_QPA_EGLFS_FB", "/dev/null");
    qputenv("QT_QPA_EGLFS_DISABLE_INPUT", "1");
    qputenv("QT_QPA_EGLFS_NO_LIBINPUT", "1");
    qputenv("QT_QPA_ENABLE_TERMINAL_KEYBOARD", "1");
    qputenv("QT_QPA_EGLFS_HIDECURSOR", "1");
    qputenv("QT_QPA_EGLFS_WIDTH", "1920");
    qputenv("QT_QPA_EGLFS_HEIGHT", "1080");
    qputenv("QT_QPA_EGLFS_PHYSICAL_WIDTH", "294");
    qputenv("QT_QPA_EGLFS_PHYSICAL_HEIGHT", "165");
    qputenv("EGL_PLATFORM", "surfaceless");
    qputenv("QSG_RHI_BACKEND", "opengl");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
}

void use_scheme_theme_inplace()
{
    auto theme = std::make_unique<SchemeTheme>();
    std::unique_ptr<QPlatformTheme> previous(std::exchange(QGuiApplicationPrivate::platform_theme, theme.release()));
}

}

int main(int argc, char* argv[])
{
    use_surfaceless_gpu_inplace();
    QGuiApplication app(argc, argv);
    app.setApplicationName("quill_tests");
    use_scheme_theme_inplace();
    const int failures = run_suite<CoreTests>(argv[0]) + run_suite<PdfTests>(argv[0]) + run_suite<CanvasTests>(argv[0])
        + run_suite<ThemeTests>(argv[0]) + run_suite<TabsTests>(argv[0]) + run_suite<GestureTests>(argv[0])
        + run_suite<ImageTests>(argv[0]) + run_suite<NotesTests>(argv[0]) + run_suite<OverlayTests>(argv[0])
        + run_suite<TouchTests>(argv[0]) + run_suite<PlatformTests>(argv[0]);
    return std::min(failures, 255);
}
