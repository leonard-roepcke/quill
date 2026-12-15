#include "theme_tests.h"

#include "../src/appfonts.h"

#include <QColor>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QStyleHints>
#include <QTest>
#include <memory>

namespace {

std::unique_ptr<QObject> make_probe(QQmlEngine* engine)
{
    QQmlComponent component(engine);
    component.setData("import QtQuick\n"
                      "QtObject {\n"
                      "    property bool dark: Mn.dark\n"
                      "    property color bg: Mn.bg\n"
                      "    property color surface: Mn.surface\n"
                      "    property color ink: Mn.ink\n"
                      "    property color accent: Mn.accent\n"
                      "    property color accentText: Mn.accentText\n"
                      "    property int radius: Mn.r\n"
                      "    property string font: Mn.fontSans\n"
                      "}\n",
        QUrl("qrc:/ThemeProbe.qml"));
    std::unique_ptr<QObject> probe(component.create());
    if (!probe)
        qWarning() << component.errors();
    return probe;
}

QColor color_of(const QObject& probe, const char* name)
{
    return probe.property(name).value<QColor>();
}

}

void ThemeTests::cleanup()
{
    QGuiApplication::styleHints()->unsetColorScheme();
}

void ThemeTests::tokens_default_to_dark()
{
    QGuiApplication::styleHints()->unsetColorScheme();
    if (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Light)
        QSKIP("platform reports a light color scheme");
    QQmlEngine engine;
    const auto probe = make_probe(&engine);
    QVERIFY(probe);
    QVERIFY(probe->property("dark").toBool());
    QCOMPARE(color_of(*probe, "bg"), QColor("#1a1b26"));
    QCOMPARE(color_of(*probe, "surface"), QColor("#24283b"));
    QCOMPARE(color_of(*probe, "ink"), QColor("#c0caf5"));
    QCOMPARE(color_of(*probe, "accent"), QColor("#a3b57e"));
    QCOMPARE(probe->property("radius").toInt(), 14);
    QCOMPARE(probe->property("font").toString(), QString("Outfit"));
}

void ThemeTests::tokens_follow_light_scheme()
{
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
    QQmlEngine engine;
    const auto probe = make_probe(&engine);
    QVERIFY(probe);
    QVERIFY(!probe->property("dark").toBool());
    QCOMPARE(color_of(*probe, "bg"), QColor("#f3efe6"));
    QCOMPARE(color_of(*probe, "surface"), QColor("#fffdf8"));
    QCOMPARE(color_of(*probe, "ink"), QColor("#2f3a1f"));
    QCOMPARE(color_of(*probe, "accent"), QColor("#5a6b3a"));
}

void ThemeTests::accent_text_token_resolves()
{
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
    QQmlEngine engine;
    const auto probe = make_probe(&engine);
    QVERIFY(probe);
    QCOMPARE(color_of(*probe, "accentText"), QColor("#fffdf8"));
    QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    QCOMPARE(color_of(*probe, "accentText"), QColor("#1a1b26"));
}

void ThemeTests::outfit_fonts_load_with_three_weights()
{
    QCOMPARE(load_app_fonts(), QStringList { "Outfit" });
    const auto styles = QFontDatabase::styles("Outfit");
    QVERIFY(styles.contains("Regular"));
    QVERIFY(styles.contains("Medium"));
    QVERIFY(styles.contains("SemiBold"));
}
