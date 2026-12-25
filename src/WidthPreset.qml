import QtQuick
import QtQuick.Controls.Basic

AbstractButton {
    id: control
    property real dotSize: 4
    property color dotColor: Mn.ink
    property bool active: false
    implicitWidth: Mn.touch ? Mn.controlHSm : Mn.controlHSm - 4
    implicitHeight: Mn.controlHSm
    focusPolicy: Qt.NoFocus
    hoverEnabled: Mn.hovers

    background: Item {
        MnShadow {
            anchors.fill: parent
            small: true
            radius: Mn.pill
            visible: control.active
        }
        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: control.active ? Mn.activeFill : control.hovered ? Mn.hover : "transparent"
            Behavior on color { ColorAnimation { duration: Mn.fast } }
        }
    }
    contentItem: Item {
        Rectangle {
            anchors.centerIn: parent
            width: control.dotSize
            height: control.dotSize
            radius: control.dotSize / 2
            color: control.active ? Mn.activeInk : control.dotColor
        }
    }
}
