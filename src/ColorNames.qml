pragma Singleton
import QtQuick

QtObject {
    readonly property var hues: [
        { end: 15, tones: [qsTr("Light red"), qsTr("Red"), qsTr("Dark red")] },
        { end: 45, tones: [qsTr("Light orange"), qsTr("Orange"), qsTr("Brown")] },
        { end: 70, tones: [qsTr("Light yellow"), qsTr("Yellow"), qsTr("Olive")] },
        { end: 160, tones: [qsTr("Light green"), qsTr("Green"), qsTr("Dark green")] },
        { end: 200, tones: [qsTr("Light teal"), qsTr("Teal"), qsTr("Dark teal")] },
        { end: 255, tones: [qsTr("Light blue"), qsTr("Blue"), qsTr("Dark blue")] },
        { end: 290, tones: [qsTr("Light purple"), qsTr("Purple"), qsTr("Dark purple")] },
        { end: 345, tones: [qsTr("Light pink"), qsTr("Pink"), qsTr("Dark pink")] }
    ]
    readonly property var gridHues: [0, 30, 55, 120, 180, 220, 272, 320]
    readonly property var gridTones: [0.8, 0.5, 0.27]

    function gridColor(row, column) {
        return Qt.hsla(gridHues[row] / 360, 0.85, gridTones[column], 1).toString()
    }

    function grey(lightness) {
        return lightness < 0.25 ? qsTr("Black") : lightness > 0.85 ? qsTr("White") : qsTr("Grey")
    }

    function describe(value) {
        const color = Qt.color(value)
        if (color.hslSaturation < 0.12 || color.hslLightness < 0.1)
            return grey(color.hslLightness)
        const degrees = color.hslHue * 360
        const family = hues.find(hue => degrees < hue.end) ?? hues[0]
        if (degrees >= 45 && degrees < 95 && color.hslSaturation < 0.5 && color.hslLightness < 0.5)
            return hues[2].tones[2]
        return family.tones[color.hslLightness > 0.7 ? 0 : color.hslLightness < 0.33 ? 2 : 1]
    }
}
