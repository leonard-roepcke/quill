#include "canvas_tests.h"
#include "core_tests.h"
#include "gesture_tests.h"
#include "pdf_tests.h"
#include "theme_tests.h"

#include <QGuiApplication>
#include <QTest>
#include <algorithm>

namespace {

template <typename Suite>
int run_suite(char* program)
{
    Suite suite;
    char* arguments[] = { program };
    return QTest::qExec(&suite, 1, arguments);
}

}

int main(int argc, char* argv[])
{
    QGuiApplication app(argc, argv);
    app.setApplicationName("quill_tests");
    const int failures = run_suite<CoreTests>(argv[0]) + run_suite<PdfTests>(argv[0]) + run_suite<CanvasTests>(argv[0])
        + run_suite<ThemeTests>(argv[0]) + run_suite<GestureTests>(argv[0]);
    return std::min(failures, 255);
}
