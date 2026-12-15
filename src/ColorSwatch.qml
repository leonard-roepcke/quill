import QtQuick
import QtQuick.Controls

AbstractButton {
    id: control
    property color swatch: "black"
    property bool active: false
    implicitWidth: 26
    implicitHeight: 34
    focusPolicy: Qt.NoFocus

    contentItem: Item {
        Rectangle {
            anchors.centerIn: parent
            width: 18
            height: 18
            radius: 9
            color: control.swatch
            border.width: control.active ? 2 : 1
            border.color: control.active ? theme.accent : "#55555c"
        }
        Rectangle {
            anchors.centerIn: parent
            visible: control.active
            width: 24
            height: 24
            radius: 12
            color: "transparent"
            border.width: 1
            border.color: theme.accent
        }
    }
    background: Item {}
}
