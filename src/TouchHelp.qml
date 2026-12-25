import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: overlay
    color: Mn.backdrop
    signal dismissed()
    signal keysRequested()

    readonly property var buttons: [
        [Icons.pen, qsTr("Pen; the eraser end always erases")],
        [Icons.highlighter, qsTr("Highlighter")],
        [Icons.eraser, qsTr("Stroke eraser")],
        [Icons.lasso, qsTr("Lasso; freeform or rectangle")],
        [Icons.aspect, qsTr("Keep proportions while resizing a selection")],
        [Icons.laser, qsTr("Laser pointer")],
        [Icons.addPage, qsTr("Insert or delete pages")],
        [Icons.menu, qsTr("Zoom, open, paste, export and sync")],
        [Icons.home, qsTr("Back to the start screen; everything is saved")]
    ]
    readonly property var gestures: [
        [qsTr("One finger"), qsTr("Scroll")],
        [qsTr("Pinch"), qsTr("Zoom")],
        [qsTr("Two-finger tap"), qsTr("Undo")],
        [qsTr("Three-finger tap"), qsTr("Redo")],
        [qsTr("Hold the pen still"), qsTr("Turn the stroke into a clean shape")],
        [qsTr("Tap the open tab"), qsTr("Move or close it")]
    ]

    function close() { dismissed() }

    onVisibleChanged: visible ? Mn.track(overlay) : Mn.untrack(overlay)
    Component.onDestruction: Mn.untrack(overlay)

    MouseArea {
        anchors.fill: parent
        onClicked: overlay.dismissed()
    }

    Rectangle {
        anchors.centerIn: parent
        width: Math.min(480, overlay.width - 2 * Mn.s4)
        height: Math.min(content.implicitHeight + 2 * Mn.s5, overlay.height - 2 * Mn.s4)
        radius: Mn.rLg
        color: Mn.surface
        border.width: Mn.borderPopup
        border.color: Mn.line

        MouseArea { anchors.fill: parent }

        Flickable {
            id: scroller
            anchors.fill: parent
            anchors.margins: Mn.s5
            contentHeight: content.implicitHeight
            boundsBehavior: Flickable.StopAtBounds
            clip: true
            ScrollBar.vertical: MnScrollBar {}
            Binding on maximumFlickVelocity { when: Mn.eink; value: 1 }

            ColumnLayout {
                id: content
                width: scroller.width
                spacing: Mn.s3

                Text {
                    text: qsTr("Help")
                    color: Mn.ink
                    font.family: Mn.fontSans
                    font.pixelSize: Mn.fsXl
                    font.weight: Mn.weightSemibold
                }
                Repeater {
                    model: overlay.buttons
                    RowLayout {
                        id: buttonRow
                        required property var modelData
                        spacing: Mn.s4
                        IconGlyph {
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            path: buttonRow.modelData[0]
                            color: Mn.ink
                        }
                        HelpText { text: buttonRow.modelData[1] }
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: Mn.border
                    color: Mn.line
                }
                Repeater {
                    model: overlay.gestures
                    RowLayout {
                        id: gestureRow
                        required property var modelData
                        spacing: Mn.s3
                        HelpText {
                            Layout.preferredWidth: 1
                            text: gestureRow.modelData[0]
                            font.weight: Mn.weightSemibold
                        }
                        HelpText {
                            Layout.preferredWidth: 1
                            text: gestureRow.modelData[1]
                        }
                    }
                }
                Flow {
                    Layout.fillWidth: true
                    Layout.topMargin: Mn.s2
                    spacing: Mn.s2
                    MnButton { text: qsTr("Close"); onClicked: overlay.dismissed() }
                    MnButton { secondary: true; text: qsTr("Keyboard shortcuts"); onClicked: overlay.keysRequested() }
                }
            }
        }
    }

    component HelpText: Text {
        Layout.fillWidth: true
        wrapMode: Text.WordWrap
        color: Mn.ink
        font.family: Mn.fontSans
        font.pixelSize: Mn.fsMd
        font.weight: Mn.weightRegular
    }
}
