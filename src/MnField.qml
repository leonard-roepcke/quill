import QtQuick
import QtQuick.Controls.Basic

TextField {
    id: field
    implicitHeight: Mn.controlHLg
    leftPadding: Mn.s3
    rightPadding: Mn.s3
    color: Mn.ink
    font.family: Mn.fontSans
    font.pixelSize: Mn.fsBase
    placeholderTextColor: Mn.placeholder
    font.weight: Mn.weightRegular
    selectByMouse: true
    background: Rectangle {
        radius: Mn.rSm
        color: Mn.surface2
        border.width: field.activeFocus ? Mn.focusWidth : Mn.border
        border.color: field.activeFocus ? Mn.focus : Mn.line
    }
}
