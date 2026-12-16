import QtQuick
import Quill 1.0

Item {
    id: editor
    property int tool: 0
    property int lassoMode: 0
    property var colorIndexes: [0, 0, 0, 0, 0]
    property var widthIndexes: [1, 1, 1, 1, 1]
    readonly property var palettes: [
        ["#111111", "#1f5fd6", "#d32f2f", "#2e8b3e", Mn.accent],
        ["#ffe14d", "#7ce38b", "#ff8ad8", "#7cc7ff", Mn.accent],
        [],
        [],
        []
    ]
    readonly property var widthPresets: [[0.8, 1.6, 3.0], [8, 14, 22], [3, 8, 16], [], []]
    readonly property var swatches: palettes[tool]
    readonly property var widths: widthPresets[tool]
    readonly property bool usesColor: swatches.length > 0
    readonly property bool usesWidth: widths.length > 0
    readonly property int colorIndex: colorIndexes[tool]
    readonly property int widthIndex: widthIndexes[tool]
    readonly property color color: usesColor ? swatches[colorIndex] : "#111111"
    readonly property real penWidth: usesWidth ? widths[widthIndex] : 1
    readonly property int currentPage: canvas.currentPage
    readonly property bool hasSelection: canvas.hasSelection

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
    function duplicateSelection() { canvas.duplicateSelection() }
    function clearSelection() { canvas.clearSelection() }
    function paste() {
        if (!canvas.pasteImage())
            backend.report(qsTr("No image on the clipboard"))
    }
    function selectLasso() {
        if (tool === 3)
            lassoMode = 1 - lassoMode
        else
            tool = 3
    }

    Rectangle {
        anchors.fill: parent
        color: Mn.bg
    }

    InkCanvas {
        id: canvas
        anchors.fill: parent
        store: backend.store
        tool: editor.tool
        lassoMode: editor.lassoMode
        color: editor.color
        penWidth: editor.penWidth
        accentColor: Mn.accent
        onGestureUndo: backend.report(qsTr("Undo"))
        onGestureRedo: backend.report(qsTr("Redo"))
    }

    Connections {
        target: backend
        function onDocumentChanged() {
            if (backend.hasDocument)
                canvas.fitWidth()
        }
    }

    SelectionBar {
        target: canvas.selectionRect
        topLimit: toolbar.y + toolbar.height + Mn.s2
        visible: canvas.hasSelection
        onDuplicateRequested: canvas.duplicateSelection()
        onDeleteRequested: canvas.deleteSelection()
        onDeselectRequested: canvas.clearSelection()
    }

    FloatingToolbar {
        id: toolbar
        editor: editor
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Mn.s3
    }
}
