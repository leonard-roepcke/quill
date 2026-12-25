import QtQuick
import QtQuick.Controls.Basic

AbstractButton {
    id: row
    property string iconPath: ""
    property string hint: ""
    property bool danger: false
    implicitWidth: Math.max(220, label.implicitWidth + hintLabel.implicitWidth + 3 * Mn.s4 + 20)
    implicitHeight: Mn.controlH
    focusPolicy: Qt.NoFocus
    hoverEnabled: Mn.hovers
    opacity: enabled ? 1 : Mn.disabledOpacity
    readonly property bool faded: Mn.eink && !enabled
    readonly property color tint: faded ? Mn.disabled : danger ? Mn.danger : Mn.ink

    background: Rectangle {
        radius: Mn.rSm
        color: row.hovered || row.down ? Mn.hover : "transparent"
        Behavior on color { ColorAnimation { duration: Mn.fast } }
    }
    contentItem: Item {
        IconGlyph {
            id: glyph
            anchors.left: parent.left
            anchors.leftMargin: Mn.s3
            anchors.verticalCenter: parent.verticalCenter
            width: 20
            height: 20
            visible: row.iconPath.length > 0
            path: row.iconPath
            color: row.faded ? Mn.disabled : row.danger ? Mn.danger : Mn.muted
        }
        Text {
            id: label
            anchors.left: glyph.visible ? glyph.right : parent.left
            anchors.leftMargin: Mn.s3
            anchors.verticalCenter: parent.verticalCenter
            text: row.text
            color: row.tint
            font.family: Mn.fontSans
            font.pixelSize: Mn.fsMd
            font.weight: Mn.weightMedium
        }
        Text {
            id: hintLabel
            anchors.right: parent.right
            anchors.rightMargin: Mn.s3
            anchors.verticalCenter: parent.verticalCenter
            text: row.hint
            color: Mn.muted
            font.family: Mn.fontSans
            font.pixelSize: Mn.fsXs
        }
    }
}
