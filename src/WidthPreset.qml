import QtQuick
import QtQuick.Controls

AbstractButton {
    id: control
    property real dotSize: 4
    property color dotColor: "white"
    property bool active: false
    implicitWidth: 26
    implicitHeight: 34
    focusPolicy: Qt.NoFocus

    background: Rectangle {
        radius: Math.min(4, theme.radius)
        color: control.active ? "#3a3a42" : "transparent"
    }
    contentItem: Item {
        Rectangle {
            anchors.centerIn: parent
            width: control.dotSize
            height: control.dotSize
            radius: control.dotSize / 2
            color: control.dotColor
        }
    }
}
