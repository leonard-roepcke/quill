import QtQuick
import QtQuick.Controls.Basic

AbstractButton {
    id: control
    property bool secondary: false
    property bool large: false
    implicitHeight: large ? Mn.controlHLg : Mn.controlH
    implicitWidth: label.implicitWidth + (large ? 56 : 2 * (Mn.s4 + Mn.s1))
    hoverEnabled: Mn.hovers
    font.family: Mn.fontSans
    font.pixelSize: large ? Mn.fsBase : Mn.fsMd
    font.weight: Mn.weightSemibold

    background: Rectangle {
        radius: Mn.r
        border.width: Mn.borderStrong
        border.color: control.secondary ? (control.hovered ? Mn.ink : Mn.lineStrong)
            : (control.hovered ? Mn.accentHover : Mn.accent)
        color: control.secondary ? (control.hovered ? Mn.surface : "transparent")
            : (control.hovered ? Mn.accentHover : Mn.accent)
        Behavior on color { ColorAnimation { duration: Mn.fast } }
        Behavior on border.color { ColorAnimation { duration: Mn.fast } }

        Rectangle {
            anchors.fill: parent
            anchors.margins: -(Mn.focusWidth + 2)
            radius: Mn.r + Mn.focusWidth + 2
            visible: control.visualFocus
            color: "transparent"
            border.width: Mn.focusWidth
            border.color: Mn.focus
        }
    }
    contentItem: Text {
        id: label
        text: control.text
        font: control.font
        color: control.secondary ? Mn.ink : Mn.accentText
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
}
