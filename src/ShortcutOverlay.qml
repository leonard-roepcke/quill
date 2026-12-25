import QtQuick
import QtQuick.Layouts

Rectangle {
    id: overlay
    color: Mn.backdrop
    signal dismissed()

    function close() { dismissed() }

    onVisibleChanged: visible ? Mn.track(overlay) : Mn.untrack(overlay)
    Component.onDestruction: Mn.untrack(overlay)

    readonly property var rows: [
        ["P / H / E / L", qsTr("Pen, highlighter, eraser, lasso")],
        ["K", qsTr("Laser pointer")],
        ["L (again)", qsTr("Switch freeform / rectangle lasso")],
        ["1 – 5", qsTr("Pick a color")],
        ["Ctrl+Z", qsTr("Undo")],
        ["Ctrl+Shift+Z / Ctrl+Y", qsTr("Redo")],
        ["Delete", qsTr("Delete selection")],
        ["Ctrl+D", qsTr("Duplicate selection")],
        ["Ctrl+V", qsTr("Paste image")],
        ["Esc", qsTr("Deselect")],
        ["Ctrl+= / Ctrl+-", qsTr("Zoom in and out")],
        ["Ctrl+0", qsTr("Fit width")],
        ["Ctrl+O", qsTr("Open PDF or notebook")],
        ["Ctrl+N / Ctrl+T", qsTr("New tab")],
        ["Ctrl+W", qsTr("Close tab")],
        ["Ctrl+Tab / Ctrl+1 – 9", qsTr("Switch tab")],
        ["Ctrl+Shift+N", qsTr("Insert page after this one")],
        ["Ctrl+E", qsTr("Export PDF")],
        ["?", qsTr("Show or hide shortcuts")],
        ["Q / Ctrl+Q", qsTr("Quit")]
    ]

    opacity: visible || Mn.eink ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Mn.med; easing.type: Easing.Bezier; easing.bezierCurve: Mn.ease } }

    MouseArea {
        anchors.fill: parent
        onClicked: overlay.dismissed()
    }

    MnShadow {
        anchors.fill: box
        radius: Mn.rLg
    }

    Rectangle {
        id: box
        anchors.centerIn: parent
        anchors.verticalCenterOffset: overlay.visible || Mn.eink ? 0 : Mn.s2
        width: Math.min(content.implicitWidth + 2 * 28, overlay.width - 2 * Mn.s4)
        height: content.implicitHeight + 2 * 28
        radius: Mn.rLg
        color: Mn.surface
        border.width: Mn.borderPopup
        border.color: Mn.line
        Behavior on anchors.verticalCenterOffset { NumberAnimation { duration: Mn.med; easing.type: Easing.Bezier; easing.bezierCurve: Mn.ease } }

        MouseArea { anchors.fill: parent }

        ColumnLayout {
            id: content
            anchors.fill: parent
            anchors.margins: 28
            spacing: Mn.s4

            Text {
                text: qsTr("Keyboard shortcuts")
                color: Mn.ink
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsXl
                font.weight: Mn.weightSemibold
                font.letterSpacing: Mn.fsXl * Mn.headingTracking
            }

            GridLayout {
                columns: 2
                columnSpacing: Mn.s5
                rowSpacing: Mn.s2
                Repeater {
                    model: overlay.rows
                    delegate: Row {
                        id: keyRow
                        required property var modelData
                        required property int index
                        Layout.row: index
                        Layout.column: 0
                        spacing: Mn.s1
                        Repeater {
                            model: keyRow.modelData[0].split(" / ")
                            MnKbd {
                                required property string modelData
                                text: modelData
                            }
                        }
                    }
                }
                Repeater {
                    model: overlay.rows
                    delegate: Text {
                        required property var modelData
                        required property int index
                        Layout.row: index
                        Layout.column: 1
                        Layout.fillWidth: true
                        text: modelData[1]
                        color: Mn.ink
                        font.family: Mn.fontSans
                        font.pixelSize: Mn.fsMd
                    }
                }
            }
        }
    }
}
