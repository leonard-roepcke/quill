import QtQuick

Rectangle {
    id: kbd
    property string text: ""
    implicitWidth: label.implicitWidth + 12
    implicitHeight: label.implicitHeight + 2 * Mn.s1 + 1
    radius: Mn.rXs
    color: Mn.line
    Rectangle {
        anchors.fill: parent
        anchors.margins: Mn.border
        anchors.bottomMargin: 2
        radius: Mn.rXs - 1
        color: Mn.surface2
    }
    Text {
        id: label
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -0.5
        text: kbd.text
        color: Mn.muted
        font.family: Mn.fontSans
        font.pixelSize: 12
        font.weight: Mn.weightMedium
        font.features: { "tnum": 1 }
    }
}
