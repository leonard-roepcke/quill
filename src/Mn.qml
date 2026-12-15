pragma Singleton
import QtQuick

QtObject {
    readonly property bool dark: Qt.styleHints.colorScheme !== Qt.ColorScheme.Light

    readonly property string fontSans: "Outfit"
    readonly property string fontMono: "JetBrains Mono"
    readonly property int weightRegular: Font.Normal
    readonly property int weightMedium: Font.Medium
    readonly property int weightSemibold: Font.DemiBold

    readonly property int fsXs: 13
    readonly property int fsSm: 14
    readonly property int fsMd: 15
    readonly property int fsBase: 16
    readonly property int fsLg: 18
    readonly property int fsXl: 22
    readonly property int fs2xl: 30
    readonly property real headingTracking: -0.015
    readonly property real displayTracking: -0.025

    readonly property int s1: 4
    readonly property int s2: 8
    readonly property int s3: 12
    readonly property int s4: 16
    readonly property int s5: 24
    readonly property int s6: 32
    readonly property int s7: 48
    readonly property int s8: 64
    readonly property int s9: 96

    readonly property int rXs: 6
    readonly property int rSm: 10
    readonly property int r: 14
    readonly property int rLg: 20
    readonly property int pill: 999
    readonly property real border: 1
    readonly property real borderStrong: 1.5
    readonly property int focusWidth: 2

    readonly property int controlH: 44
    readonly property int controlHSm: 36
    readonly property int controlHLg: 52

    readonly property int fast: 150
    readonly property int med: 300
    readonly property int slow: 450
    readonly property var ease: [0.2, 0.7, 0.2, 1, 1, 1]

    readonly property color bg: dark ? "#1a1b26" : "#f3efe6"
    readonly property color surface: dark ? "#24283b" : "#fffdf8"
    readonly property color surface2: dark ? "#1f2231" : "#ebe6da"
    readonly property color ink: dark ? "#c0caf5" : "#2f3a1f"
    readonly property color muted: dark ? "#8b93bd" : "#62664f"
    readonly property color line: dark ? "#343a5a" : "#ddd5c3"
    readonly property color lineStrong: dark ? "#6c739c" : "#928669"
    readonly property color accent: dark ? "#a3b57e" : "#5a6b3a"
    readonly property color accentHover: dark ? "#b7c795" : "#4a5930"
    readonly property color accentText: dark ? "#1a1b26" : "#fffdf8"
    readonly property color danger: dark ? "#f7768e" : "#b4452f"
    readonly property color success: dark ? "#9ece6a" : "#3f7d3a"
    readonly property color warning: dark ? "#e0af68" : "#9a6110"
    readonly property color info: dark ? "#7dcfff" : "#33687a"
    readonly property color statusText: dark ? "#1a1b26" : "#fffdf8"
    readonly property color backdrop: dark ? Qt.rgba(10 / 255, 11 / 255, 18 / 255, 0.6) : Qt.rgba(30 / 255, 32 / 255, 20 / 255, 0.45)

    readonly property color accentSoft: mix(accent, surface, 0.13)
    readonly property color hover: Qt.rgba(ink.r, ink.g, ink.b, 0.07)
    readonly property color focus: accent

    readonly property color shadowNear: dark ? Qt.rgba(0, 0, 0, 0.25) : Qt.rgba(47 / 255, 58 / 255, 31 / 255, 0.06)
    readonly property color shadowFar: dark ? Qt.rgba(0, 0, 0, 0.45) : Qt.rgba(47 / 255, 58 / 255, 31 / 255, 0.12)
    readonly property color shadowSm: dark ? Qt.rgba(0, 0, 0, 0.35) : Qt.rgba(47 / 255, 58 / 255, 31 / 255, 0.14)

    function mix(top, base, amount) {
        return Qt.rgba(top.r * amount + base.r * (1 - amount), top.g * amount + base.g * (1 - amount),
            top.b * amount + base.b * (1 - amount), 1)
    }
}
