import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import Quill 1.0

Item {
    id: editor
    property int tool: 0
    property var colorIndexes: [0, 0, 0, 0]
    property var widthIndexes: [1, 1, 1, 1]
    readonly property var palettes: [
        ["#111111", "#1f5fd6", "#d32f2f", "#2e8b3e", theme.accent],
        ["#ffe14d", "#7ce38b", "#ff8ad8", "#7cc7ff", theme.accent],
        [],
        []
    ]
    readonly property var widthPresets: [[0.8, 1.6, 3.0], [8, 14, 22], [3, 8, 16], []]
    readonly property var swatches: palettes[tool]
    readonly property var widths: widthPresets[tool]
    readonly property bool usesColor: swatches.length > 0
    readonly property bool usesWidth: widths.length > 0
    readonly property int colorIndex: colorIndexes[tool]
    readonly property int widthIndex: widthIndexes[tool]
    readonly property color color: usesColor ? swatches[colorIndex] : "#111111"
    readonly property real penWidth: usesWidth ? widths[widthIndex] : 1
    readonly property int currentPage: canvas.currentPage

    function selectColor(index) {
        if (!usesColor || index < 0 || index >= swatches.length)
            return
        const next = colorIndexes.slice()
        next[tool] = index
        colorIndexes = next
    }

    function selectWidth(index) {
        if (!usesWidth || index < 0 || index >= widths.length)
            return
        const next = widthIndexes.slice()
        next[tool] = index
        widthIndexes = next
    }

    function addPage() {
        backend.store.insertBlankPage(canvas.currentPage, backend.store.pageTemplateAt(canvas.currentPage))
        canvas.scrollToPage(canvas.currentPage + 1)
    }

    function zoomBy(factor) {
        canvas.zoomBy(factor, Qt.point(canvas.width / 2, canvas.height / 2))
    }

    function fitWidth() { canvas.fitWidth() }
    function deleteSelection() { canvas.deleteSelection() }

    Rectangle {
        anchors.fill: parent
        color: "#2a2a2e"
    }

    InkCanvas {
        id: canvas
        anchors.fill: parent
        store: backend.store
        tool: editor.tool
        color: editor.color
        penWidth: editor.penWidth
        accentColor: theme.accent
    }

    Connections {
        target: backend
        function onDocumentChanged() {
            if (backend.hasDocument)
                canvas.fitWidth()
        }
    }

    FloatingToolbar {
        editor: editor
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: 8
    }
}
