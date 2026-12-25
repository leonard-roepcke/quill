import QtQuick
import QtQuick.Controls.Basic

ToolTip {
    id: tip
    delay: 600
    padding: 0
    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? parent.height + Mn.s2 : 0
    margins: Mn.s2
    enter: Mn.eink ? null : fadeIn
    exit: Mn.eink ? null : fadeOut

    readonly property Transition fadeIn: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Mn.fast }
    }
    readonly property Transition fadeOut: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Mn.fast }
    }
    background: Rectangle {
        radius: Mn.rXs
        color: Mn.ink
    }
    contentItem: Text {
        leftPadding: 9
        rightPadding: 9
        topPadding: 6
        bottomPadding: 6
        text: tip.text
        color: Mn.bg
        font.family: Mn.fontSans
        font.pixelSize: 12
        font.weight: Mn.weightMedium
    }
}
