import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

GridLayout {
    id: picker
    property real hue: 0.6
    property real saturation: 0.8
    property real value: 0.7
    readonly property color current: Qt.hsva(hue, saturation, value, 1)
    readonly property string hex: current.toString().substring(0, 7)
    readonly property int knob: 28
    signal picked(string value)

    columns: 1
    rowSpacing: Mn.s3
    implicitWidth: 236

    function load(color) {
        const parsed = Qt.color(color)
        if (parsed.hsvHue >= 0)
            hue = parsed.hsvHue
        saturation = parsed.hsvSaturation
        value = parsed.hsvValue
    }

    function applyHex(text) {
        if (!colorMemory.isValidColor(text))
            return false
        load(colorMemory.normalized(text))
        return true
    }

    function clamp01(number) {
        return Math.max(0, Math.min(1, number))
    }

    Rectangle {
        id: square
        Layout.row: 1
        visible: !Mn.eink
        Layout.fillWidth: true
        Layout.preferredHeight: 168
        radius: Mn.rSm
        color: Qt.hsva(picker.hue, 1, 1, 1)
        border.width: Mn.border
        border.color: Mn.line

        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: "white" }
                GradientStop { position: 1; color: "#00ffffff" }
            }
        }
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            gradient: Gradient {
                GradientStop { position: 0; color: "#00000000" }
                GradientStop { position: 1; color: "black" }
            }
        }
        Knob {
            x: picker.saturation * square.width - width / 2
            y: (1 - picker.value) * square.height - height / 2
            fill: picker.current
        }
        MouseArea {
            anchors.fill: parent
            anchors.margins: -Mn.s2
            preventStealing: true
            function update(mouse) {
                picker.saturation = picker.clamp01((mouse.x - Mn.s2) / square.width)
                picker.value = 1 - picker.clamp01((mouse.y - Mn.s2) / square.height)
            }
            onPressed: mouse => update(mouse)
            onPositionChanged: mouse => update(mouse)
        }
    }

    Rectangle {
        id: hueBar
        Layout.row: 2
        visible: !Mn.eink
        Layout.fillWidth: true
        Layout.preferredHeight: 28
        radius: height / 2
        border.width: Mn.border
        border.color: Mn.line
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0 / 6; color: "#ff0000" }
            GradientStop { position: 1 / 6; color: "#ffff00" }
            GradientStop { position: 2 / 6; color: "#00ff00" }
            GradientStop { position: 3 / 6; color: "#00ffff" }
            GradientStop { position: 4 / 6; color: "#0000ff" }
            GradientStop { position: 5 / 6; color: "#ff00ff" }
            GradientStop { position: 6 / 6; color: "#ff0000" }
        }
        Knob {
            x: picker.hue * hueBar.width - width / 2
            anchors.verticalCenter: parent.verticalCenter
            fill: Qt.hsva(picker.hue, 1, 1, 1)
        }
        MouseArea {
            anchors.fill: parent
            anchors.margins: -Mn.s2
            preventStealing: true
            function update(mouse) {
                picker.hue = picker.clamp01((mouse.x - Mn.s2) / hueBar.width)
            }
            onPressed: mouse => update(mouse)
            onPositionChanged: mouse => update(mouse)
        }
    }

    Loader {
        Layout.row: 3
        Layout.fillWidth: true
        active: Mn.eink
        visible: active
        sourceComponent: ColorGrid {
            current: picker.current
            onPicked: value => picker.picked(value)
        }
    }

    RowLayout {
        Layout.row: Mn.touch ? 0 : 4
        Layout.fillWidth: true
        spacing: Mn.s2

        Rectangle {
            Layout.preferredWidth: Mn.controlH
            Layout.preferredHeight: Mn.controlH
            radius: Mn.rSm
            color: picker.current
            border.width: Mn.border
            border.color: Mn.swatchLine
        }
        TextField {
            id: hexField
            Layout.fillWidth: true
            Layout.preferredHeight: Mn.controlH
            text: picker.hex
            font.family: Mn.fontMono
            font.pixelSize: Mn.fsMd
            color: Mn.ink
            selectByMouse: true
            inputMethodHints: Qt.ImhNoPredictiveText
            validator: RegularExpressionValidator { regularExpression: /#?[0-9a-fA-F]{0,6}/ }
            leftPadding: Mn.s3
            background: Rectangle {
                radius: Mn.rSm
                color: Mn.surface2
                border.width: hexField.activeFocus ? Mn.focusWidth : Mn.border
                border.color: hexField.activeFocus ? Mn.focus : Mn.line
            }
            onEditingFinished: {
                picker.applyHex(text)
                text = Qt.binding(() => picker.hex)
            }
            onAccepted: if (picker.applyHex(text)) picker.picked(picker.hex)
        }
        MnButton {
            Layout.preferredHeight: Mn.controlH
            text: qsTr("Use")
            onClicked: {
                picker.applyHex(hexField.text)
                picker.picked(picker.hex)
            }
        }
    }

    component Knob: Rectangle {
        property color fill: "white"
        width: picker.knob
        height: picker.knob
        radius: width / 2
        color: fill
        border.width: 3
        border.color: "white"
        Rectangle {
            anchors.fill: parent
            anchors.margins: -1
            radius: width / 2
            color: "transparent"
            border.width: 1
            border.color: Qt.rgba(0, 0, 0, 0.35)
        }
    }
}
