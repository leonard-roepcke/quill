import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Rectangle {
    id: overlay
    color: "#cc0e0e10"
    signal dismissed()

    readonly property var rows: [
        ["P / H / E / L", qsTr("Pen, highlighter, eraser, lasso")],
        ["1 – 5", qsTr("Pick a color")],
        ["Ctrl+Z", qsTr("Undo")],
        ["Ctrl+Shift+Z / Ctrl+Y", qsTr("Redo")],
        ["Delete", qsTr("Delete selection")],
        ["Ctrl+= / Ctrl+-", qsTr("Zoom in and out")],
        ["Ctrl+0", qsTr("Fit width")],
        ["Ctrl+O", qsTr("Open PDF or notebook")],
        ["Ctrl+N", qsTr("New notebook")],
        ["Ctrl+E", qsTr("Export PDF")],
        ["?", qsTr("Show or hide shortcuts")],
        ["Q / Ctrl+Q", qsTr("Quit")]
    ]

    MouseArea {
        anchors.fill: parent
        onClicked: overlay.dismissed()
    }

    Rectangle {
        anchors.centerIn: parent
        width: grid.implicitWidth + 48
        height: grid.implicitHeight + 48
        radius: theme.radius
        color: "#1b1b1f"
        border.color: "#2c2c32"

        GridLayout {
            id: grid
            anchors.centerIn: parent
            columns: 2
            columnSpacing: 24
            rowSpacing: 8
            Repeater {
                model: overlay.rows.length * 2
                Label {
                    required property int index
                    readonly property var row: overlay.rows[Math.floor(index / 2)]
                    text: row[index % 2]
                    color: index % 2 === 0 ? theme.accent : "#e0e0e0"
                    font.pixelSize: 14
                    font.family: index % 2 === 0 ? "monospace" : Qt.application.font.family
                }
            }
        }
    }
}
