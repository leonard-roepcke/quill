import QtQuick

Rectangle {
    id: track
    default property alias content: row.data
    implicitWidth: row.implicitWidth + 6
    implicitHeight: row.implicitHeight + 6
    radius: height / 2
    color: Mn.surface2
    border.width: Mn.border
    border.color: Mn.line

    Row {
        id: row
        anchors.centerIn: parent
        spacing: 2
    }
}
