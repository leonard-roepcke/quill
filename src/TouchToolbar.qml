import QtQuick
import QtQuick.Layouts

Rectangle {
    id: bar
    required property var editor
    readonly property bool compact: width < 900
    signal helpRequested()

    implicitHeight: rows.implicitHeight + 2 * Mn.s1
    color: Mn.surface

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: Mn.border
        color: Mn.line
    }

    Column {
        id: rows
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: Mn.s1
        anchors.rightMargin: Mn.s1
        anchors.verticalCenter: parent.verticalCenter
        spacing: Mn.s1

        RowLayout {
            width: parent.width
            spacing: 2

            BarButton { iconPath: Icons.home; tip: qsTr("Close document"); onClicked: backend.closeDocument() }
            ToolButtons {}
            BarSlot { active: !bar.compact; sourceComponent: optionControls }
            Item { Layout.fillWidth: true }
            BarButton {
                iconPath: Icons.undo
                tip: qsTr("Undo")
                enabled: backend.store.canUndo
                onClicked: backend.store.undo()
            }
            BarButton {
                iconPath: Icons.redo
                tip: qsTr("Redo")
                enabled: backend.store.canRedo
                onClicked: backend.store.redo()
            }
            BarSlot { active: !bar.compact; sourceComponent: pageControls }
            TouchMenu { editor: bar.editor; onHelpRequested: bar.helpRequested() }
        }

        RowLayout {
            width: parent.width
            visible: bar.compact
            spacing: 2

            BarSlot { active: bar.compact; sourceComponent: optionControls }
            Item { Layout.fillWidth: true }
            BarSlot { active: bar.compact; sourceComponent: pageControls }
        }
    }

    Component {
        id: optionControls
        RowLayout {
            spacing: 2
            MnSegmented {
                visible: bar.editor.tool === 3
                BarButton {
                    iconPath: Icons.lasso
                    tip: qsTr("Freeform lasso")
                    active: bar.editor.lassoMode === 0
                    onClicked: bar.editor.lassoMode = 0
                }
                BarButton {
                    iconPath: Icons.lassoRect
                    tip: qsTr("Rectangle select")
                    active: bar.editor.lassoMode === 1
                    onClicked: bar.editor.lassoMode = 1
                }
            }
            ColorButton {
                visible: bar.editor.usesColor
                editor: bar.editor
            }
            MnSegmented {
                visible: bar.editor.usesWidth
                Repeater {
                    model: bar.editor.usesWidth ? bar.editor.widths : []
                    WidthPreset {
                        required property var modelData
                        required property int index
                        dotSize: 5 + index * 5
                        active: bar.editor.widthIndex === index
                        Accessible.name: qsTr("Width %1").arg(modelData)
                        onClicked: bar.editor.selectWidth(index)
                    }
                }
            }
        }
    }

    Component {
        id: pageControls
        RowLayout {
            spacing: 2
            PageMenuButton { editor: bar.editor; iconPath: Icons.addPage }
            BarButton {
                visible: Mn.eink
                iconPath: Icons.previous
                tip: qsTr("Previous page")
                enabled: bar.editor.currentPage > 0
                onClicked: bar.editor.jumpPage(-1)
            }
            Text {
                Layout.minimumWidth: 52
                horizontalAlignment: Text.AlignHCenter
                color: Mn.ink
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsSm
                font.weight: Mn.weightMedium
                font.features: { "tnum": 1 }
                text: qsTr("%1 / %2").arg(bar.editor.currentPage + 1).arg(backend.store.pageCount)
            }
            BarButton {
                visible: Mn.eink
                iconPath: Icons.next
                tip: qsTr("Next page")
                enabled: bar.editor.currentPage + 1 < backend.store.pageCount
                onClicked: bar.editor.jumpPage(1)
            }
        }
    }

    component BarSlot: Loader { visible: active }

    component ToolButtons: MnSegmented {
        Repeater {
            model: [
                { icon: Icons.pen, tip: qsTr("Pen") },
                { icon: Icons.highlighter, tip: qsTr("Highlighter") },
                { icon: Icons.eraser, tip: qsTr("Eraser") },
                { icon: Icons.lasso, tip: qsTr("Lasso") },
                { icon: Icons.laser, tip: qsTr("Laser pointer") }
            ]
            BarButton {
                required property var modelData
                required property int index
                iconPath: modelData.icon
                tip: modelData.tip
                active: bar.editor.tool === index
                onClicked: bar.editor.tool = index
            }
        }
    }
}
