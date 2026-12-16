import QtQuick
import QtQuick.Controls.Basic

AbstractButton {
    id: control
    property color swatch: "black"
    property bool active: false
    property int size: 28
    implicitWidth: size
    implicitHeight: Mn.controlHSm
    focusPolicy: Qt.NoFocus
    hoverEnabled: true

    contentItem: Item {
        Rectangle {
            anchors.centerIn: parent
            width: control.size
            height: control.size
            radius: width / 2
            color: "transparent"
            border.width: Mn.focusWidth
            border.color: control.active ? Mn.accent : control.hovered ? Mn.lineStrong : "transparent"
            Behavior on border.color { ColorAnimation { duration: Mn.fast } }
        }
        Rectangle {
            anchors.centerIn: parent
            width: control.size - 8
            height: control.size - 8
            radius: width / 2
            color: control.swatch
            border.width: Mn.border
            border.color: Qt.rgba(Mn.ink.r, Mn.ink.g, Mn.ink.b, 0.22)
        }
    }
    background: Item {}
}
