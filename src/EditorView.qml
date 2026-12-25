import QtQuick
import Quill 1.0

Item {
    id: editor
    readonly property Item view: editor
    property int tool: 0
    property int lassoMode: 0
    property bool keepAspect: true
    property int insertTemplate: 1
    property var widthIndexes: [1, 1, 1, 1, 1]
    readonly property var palettes: [
        ["#111111", "#1f5fd6", "#d32f2f", "#2e8b3e", Mn.brand],
        ["#ffe14d", "#7ce38b", "#ff8ad8", "#7cc7ff", Mn.brand],
        [],
        [],
        []
    ]
    readonly property var widthPresets: [[0.8, 1.6, 3.0], [8, 14, 22], [3, 8, 16], [], []]
    readonly property var swatches: palettes[tool]
    readonly property var widths: widthPresets[tool]
    readonly property bool usesColor: swatches.length > 0
    readonly property bool usesWidth: widths.length > 0
    readonly property var toolColors: {
        colorMemory.toolColors
        return [colorMemory.toolColor(0, palettes[0][0]), colorMemory.toolColor(1, palettes[1][0]), "", "", ""]
    }
    readonly property int colorIndex: swatches.findIndex(swatch => Qt.colorEqual(swatch, toolColors[tool]))
    readonly property int widthIndex: widthIndexes[tool]
    readonly property color color: usesColor ? toolColors[tool] : "#111111"
    readonly property real penWidth: usesWidth ? widths[widthIndex] : 1
    readonly property int currentPage: canvas.currentPage
    readonly property bool hasSelection: canvas.hasSelection
    readonly property real zoom: canvas.zoom
    signal helpRequested()

    function selectColor(index) {
        if (!usesColor || index < 0 || index >= swatches.length)
            return
        setColor(swatches[index].toString())
    }

    function setColor(value) {
        if (usesColor)
            colorMemory.setToolColor(tool, value)
    }

    function useCustomColor(value) {
        setColor(value)
        colorMemory.addRecent(value)
    }

    function selectWidth(index) {
        if (!usesWidth || index < 0 || index >= widths.length)
            return
        const next = widthIndexes.slice()
        next[tool] = index
        widthIndexes = next
    }

    function addPage(pageTemplate) {
        insertTemplate = pageTemplate
        const after = canvas.currentPage
        backend.store.insertBlankPage(after, pageTemplate)
        canvas.scrollToPage(after + 1)
    }

    function jumpPage(step) {
        const before = canvas.contentY
        let page = canvas.currentPage + step
        while (page >= 0 && page < backend.store.pageCount && canvas.contentY === before) {
            canvas.scrollToPage(page)
            page += step
        }
    }

    function deletePage() {
        const page = canvas.currentPage
        if (!backend.store.canDeletePage(page))
            return
        backend.store.deletePage(page)
        const message = Mn.touch ? qsTr("Page %1 deleted · Undo brings it back") : qsTr("Page %1 deleted · Ctrl+Z to undo")
        backend.report(message.arg(page + 1))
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
    function insertImage(path) {
        if (!canvas.insertImageFile(path))
            backend.report(qsTr("Cannot insert this image"))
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
        anchors.topMargin: Mn.touch ? toolbar.height : 0
        store: backend.store
        tool: editor.tool
        lassoMode: editor.lassoMode
        color: editor.color
        penWidth: editor.penWidth
        accentColor: Mn.accent
        eink: Mn.eink
        keepAspect: Mn.touch && editor.keepAspect
        penLocksAspect: !Mn.touch
        onGestureUndo: if (!Mn.eink) backend.report(qsTr("Undo"))
        onGestureRedo: if (!Mn.eink) backend.report(qsTr("Redo"))
    }

    Connections {
        target: backend
        function onDocumentChanged() {
            if (!backend.hasDocument)
                return
            canvas.fitWidth()
            editor.insertTemplate = backend.store.pageTemplateAt(0)
        }
    }

    Connections {
        target: fileBrowser
        enabled: editor.visible
        function onImageChosen(path) { editor.insertImage(path) }
    }

    Component.onCompleted: insertTemplate = backend.store.pageTemplateAt(0)

    SelectionBar {
        target: Qt.rect(canvas.x + canvas.selectionRect.x, canvas.y + canvas.selectionRect.y,
            canvas.selectionRect.width, canvas.selectionRect.height)
        topLimit: toolbar.y + toolbar.height + Mn.s2
        visible: canvas.hasSelection
        keepAspect: editor.keepAspect
        onAspectToggled: editor.keepAspect = !editor.keepAspect
        onDuplicateRequested: canvas.duplicateSelection()
        onDeleteRequested: canvas.deleteSelection()
        onDeselectRequested: canvas.clearSelection()
    }

    Loader {
        id: toolbar
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: parent.top
        anchors.topMargin: Mn.touch ? 0 : Mn.s3
        width: Mn.touch ? parent.width : implicitWidth
        sourceComponent: Mn.touch ? touchBar : floatingBar
    }

    Component {
        id: floatingBar
        FloatingToolbar { editor: view }
    }

    Component {
        id: touchBar
        TouchToolbar {
            editor: view
            onHelpRequested: editor.helpRequested()
        }
    }
}
