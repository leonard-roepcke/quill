pragma Singleton
import QtQuick

QtObject {
    readonly property bool eink: typeof platform !== "undefined" && platform.eink
    readonly property bool touch: typeof platform !== "undefined" && platform.touchFirst
    readonly property bool android: typeof platform !== "undefined" && platform.android
    readonly property bool hovers: !touch && !eink
    readonly property bool dark: !eink && Qt.styleHints.colorScheme !== Qt.ColorScheme.Light

    readonly property string fontSans: "Outfit"
    readonly property string fontMono: "JetBrains Mono"
    readonly property int weightRegular: eink ? Font.Medium : Font.Normal
    readonly property int weightMedium: eink ? Font.DemiBold : Font.Medium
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
    readonly property real borderStrong: eink ? 2 : 1.5
    readonly property real borderPopup: eink ? 2 : border
    readonly property int focusWidth: 2

    readonly property int controlH: 44
    readonly property int controlHSm: touch ? 44 : 36
    readonly property int controlHLg: 52

    readonly property int fast: eink ? 0 : 150
    readonly property int med: eink ? 0 : 300
    readonly property int slow: eink ? 0 : 450
    readonly property var ease: [0.2, 0.7, 0.2, 1, 1, 1]

    readonly property color bg: eink ? "#ffffff" : dark ? "#1a1b26" : "#f3efe6"
    readonly property color surface: eink ? "#ffffff" : dark ? "#24283b" : "#fffdf8"
    readonly property color surface2: eink ? "#ffffff" : dark ? "#1f2231" : "#ebe6da"
    readonly property color ink: eink ? "#000000" : dark ? "#c0caf5" : "#2f3a1f"
    readonly property color muted: eink ? ink : dark ? "#8b93bd" : "#62664f"
    readonly property color line: eink ? ink : dark ? "#343a5a" : "#ddd5c3"
    readonly property color lineStrong: eink ? ink : dark ? "#6c739c" : "#928669"
    readonly property color brand: dark ? "#a3b57e" : "#5a6b3a"
    readonly property color accent: eink ? ink : brand
    readonly property color accentHover: eink ? ink : dark ? "#b7c795" : "#4a5930"
    readonly property color accentText: eink ? bg : dark ? "#1a1b26" : "#fffdf8"
    readonly property color danger: eink ? ink : dark ? "#f7768e" : "#b4452f"
    readonly property color success: eink ? ink : dark ? "#9ece6a" : "#3f7d3a"
    readonly property color warning: eink ? ink : dark ? "#e0af68" : "#9a6110"
    readonly property color info: eink ? ink : dark ? "#7dcfff" : "#33687a"
    readonly property color statusText: eink ? bg : dark ? "#1a1b26" : "#fffdf8"
    readonly property color backdrop: eink ? "transparent" : dark ? Qt.rgba(10 / 255, 11 / 255, 18 / 255, 0.6) : Qt.rgba(30 / 255, 32 / 255, 20 / 255, 0.45)

    readonly property color accentSoft: eink ? ink : mix(accent, surface, 0.13)
    readonly property color hover: eink ? "transparent" : Qt.rgba(ink.r, ink.g, ink.b, 0.07)
    readonly property color focus: accent
    readonly property color activeFill: eink ? ink : surface
    readonly property color activeInk: eink ? bg : accent
    readonly property color placeholder: eink ? "#767676" : muted
    readonly property color disabled: "#8c8c8c"
    readonly property real disabledOpacity: eink ? 1 : 0.38
    readonly property color swatchLine: eink ? ink : Qt.rgba(ink.r, ink.g, ink.b, 0.22)

    readonly property color shadowNear: dark ? Qt.rgba(0, 0, 0, 0.25) : Qt.rgba(47 / 255, 58 / 255, 31 / 255, 0.06)
    readonly property color shadowFar: dark ? Qt.rgba(0, 0, 0, 0.45) : Qt.rgba(47 / 255, 58 / 255, 31 / 255, 0.12)
    readonly property color shadowSm: dark ? Qt.rgba(0, 0, 0, 0.35) : Qt.rgba(47 / 255, 58 / 255, 31 / 255, 0.14)

    property var openPopups: []
    property real keyboardInset: 0

    function track(popup) {
        openPopups = openPopups.filter(other => other !== popup).concat([popup])
    }

    function untrack(popup) {
        if (openPopups.includes(popup))
            openPopups = openPopups.filter(other => other !== popup)
    }

    function mix(top, base, amount) {
        return Qt.rgba(top.r * amount + base.r * (1 - amount), top.g * amount + base.g * (1 - amount),
            top.b * amount + base.b * (1 - amount), 1)
    }
}
