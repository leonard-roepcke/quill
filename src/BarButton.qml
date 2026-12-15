import QtQuick
import QtQuick.Controls.Basic

AbstractButton {
    id: control
    property string iconPath: ""
    property string tip: ""
    property bool active: false
    implicitWidth: Mn.controlHSm
    implicitHeight: Mn.controlHSm
    focusPolicy: Qt.NoFocus
    hoverEnabled: true
    opacity: enabled ? 1 : 0.38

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
            color: control.active ? Mn.surface : control.hovered ? Mn.hover : "transparent"
            Behavior on color { ColorAnimation { duration: Mn.fast } }
        }
    }
    contentItem: Item {
        IconGlyph {
            anchors.centerIn: parent
            width: 20
            height: 20
            path: control.iconPath
            color: control.active ? Mn.accent : control.hovered ? Mn.ink : Mn.muted
        }
    }

    MnTooltip {
        visible: control.hovered && control.tip.length > 0
        text: control.tip
    }
}
