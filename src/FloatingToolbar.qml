import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: bar
    required property var editor
    readonly property var icons: ({
        home: "M4 12 L12 4 L20 12 M6 10 V20 H18 V10",
        pen: "M4 20 L8 19 L19 8 L16 5 L5 16 Z M14 7 L17 10",
        highlighter: "M7 13 L14 6 L18 10 L11 17 Z M7 13 L5 19 L11 17 M4 21 H20",
        eraser: "M4 15 L12 7 L18 13 L12 19 H8 Z M8 11 L14 17 M12 19 H20",
        lassoRect: "M4 5 H8 M11 5 H13 M16 5 H20 V9 M20 12 V14 M20 17 V20 H16 M13 20 H11 M8 20 H4 V17 M4 14 V12 M4 9 V5",
        laser: "M4 20 L10.5 13.5 M15 9 m-2.5 0 a2.5 2.5 0 1 0 5 0 a2.5 2.5 0 1 0 -5 0 M15 3 V4.5 M21 9 H19.5 M19.2 4.8 L18.2 5.8 M19.2 13.2 L18.2 12.2 M10.8 4.8 L11.8 5.8",
        lasso: "M12 4 C18 4 21 7 21 10 C21 13 17 15 12 15 C7 15 3 13 3 10 C3 7 6 4 12 4 Z M8 15 C6 17 7 20 10 20",
        undo: "M9 6 L4 11 L9 16 M4 11 H15 C18 11 20 13 20 16 V18",
        redo: "M15 6 L20 11 L15 16 M20 11 H9 C6 11 4 13 4 16 V18",
        addPage: "M6 3 H14 L18 7 V21 H6 Z M12 10 V17 M8.5 13.5 H15.5",
        exportPdf: "M12 3 V15 M7 10 L12 15 L17 10 M5 20 H19"
    })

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

        BarButton { iconPath: bar.icons.home; tip: qsTr("Close document"); onClicked: backend.closeDocument() }
        ToolbarDivider {}
        MnSegmented {
            Repeater {
                model: [
                    { icon: bar.icons.pen, tip: qsTr("Pen (P)") },
                    { icon: bar.icons.highlighter, tip: qsTr("Highlighter (H)") },
                    { icon: bar.icons.eraser, tip: qsTr("Eraser (E)") },
                    { icon: bar.icons.lasso, tip: qsTr("Lasso (L)") },
                    { icon: bar.icons.laser, tip: qsTr("Laser pointer (K)") }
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
                iconPath: bar.icons.lasso
                tip: qsTr("Freeform lasso (L)")
                active: bar.editor.lassoMode === 0
                onClicked: bar.editor.lassoMode = 0
            }
            BarButton {
                iconPath: bar.icons.lassoRect
                tip: qsTr("Rectangle select (L)")
                active: bar.editor.lassoMode === 1
                onClicked: bar.editor.lassoMode = 1
            }
        }
        ToolbarDivider { visible: bar.editor.usesColor }
        Repeater {
            model: bar.editor.usesColor ? bar.editor.swatches : []
            ColorSwatch {
                required property var modelData
                required property int index
                swatch: modelData
                active: bar.editor.colorIndex === index
                onClicked: bar.editor.selectColor(index)
            }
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
            iconPath: bar.icons.undo
            tip: qsTr("Undo (Ctrl+Z)")
            enabled: backend.store.canUndo
            onClicked: backend.store.undo()
        }
        BarButton {
            iconPath: bar.icons.redo
            tip: qsTr("Redo (Ctrl+Shift+Z)")
            enabled: backend.store.canRedo
            onClicked: backend.store.redo()
        }
        BarButton { iconPath: bar.icons.addPage; tip: qsTr("Add page after this one"); onClicked: bar.editor.addPage() }
        BarButton {
            iconPath: bar.icons.exportPdf
            tip: qsTr("Export PDF (Ctrl+E)")
            enabled: !backend.exporting
            onClicked: backend.exportPdf()
        }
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
