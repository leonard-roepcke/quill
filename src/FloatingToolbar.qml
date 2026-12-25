import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: bar
    required property var editor

    implicitWidth: row.implicitWidth + 2 * Mn.s2 - 2
    implicitHeight: 52
    radius: height / 2
    color: Mn.surface
    border.color: Mn.line
    border.width: Mn.border

    MnShadow {
        anchors.fill: parent
        radius: bar.radius
        z: -1
    }

    RowLayout {
        id: row
        anchors.centerIn: parent
        spacing: 2

        BarButton { iconPath: Icons.home; tip: qsTr("Close document"); onClicked: backend.closeDocument() }
        ToolbarDivider {}
        MnSegmented {
            Repeater {
                model: [
                    { icon: Icons.pen, tip: qsTr("Pen (P)") },
                    { icon: Icons.highlighter, tip: qsTr("Highlighter (H)") },
                    { icon: Icons.eraser, tip: qsTr("Eraser (E)") },
                    { icon: Icons.lasso, tip: qsTr("Lasso (L)") },
                    { icon: Icons.laser, tip: qsTr("Laser pointer (K)") }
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
        ToolbarDivider { visible: bar.editor.tool === 3 }
        MnSegmented {
            visible: bar.editor.tool === 3
            BarButton {
                iconPath: Icons.lasso
                tip: qsTr("Freeform lasso (L)")
                active: bar.editor.lassoMode === 0
                onClicked: bar.editor.lassoMode = 0
            }
            BarButton {
                iconPath: Icons.lassoRect
                tip: qsTr("Rectangle select (L)")
                active: bar.editor.lassoMode === 1
                onClicked: bar.editor.lassoMode = 1
            }
        }
        ToolbarDivider { visible: bar.editor.usesColor }
        ColorButton {
            visible: bar.editor.usesColor
            editor: bar.editor
        }
        ToolbarDivider { visible: bar.editor.usesWidth }
        MnSegmented {
            visible: bar.editor.usesWidth
            Repeater {
                model: bar.editor.usesWidth ? bar.editor.widths : []
                WidthPreset {
                    required property int index
                    dotSize: 4 + index * 4
                    active: bar.editor.widthIndex === index
                    onClicked: bar.editor.selectWidth(index)
                }
            }
        }
        ToolbarDivider {}
        BarButton {
            iconPath: Icons.undo
            tip: qsTr("Undo (Ctrl+Z)")
            enabled: backend.store.canUndo
            onClicked: backend.store.undo()
        }
        BarButton {
            iconPath: Icons.redo
            tip: qsTr("Redo (Ctrl+Shift+Z)")
            enabled: backend.store.canRedo
            onClicked: backend.store.redo()
        }
        PageMenuButton { editor: bar.editor; iconPath: Icons.addPage }
        BarButton {
            iconPath: Icons.exportPdf
            tip: qsTr("Export PDF (Ctrl+E)")
            enabled: !backend.exporting
            onClicked: backend.exportPdf()
        }
        OverflowButton {}
        ToolbarDivider {}
        Text {
            Layout.leftMargin: Mn.s1
            Layout.rightMargin: Mn.s3
            color: Mn.muted
            font.family: Mn.fontSans
            font.pixelSize: Mn.fsSm
            font.weight: Mn.weightMedium
            font.features: { "tnum": 1 }
            text: qsTr("%1 / %2").arg(bar.editor.currentPage + 1).arg(backend.store.pageCount)
        }
    }
}
