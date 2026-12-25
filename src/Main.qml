import QtQuick
import QtQuick.Controls.Basic

ApplicationWindow {
    id: win
    width: 1200
    height: 860
    minimumWidth: 640
    minimumHeight: 460
    visible: true
    title: backend.hasDocument ? backend.title + " – Quill" : "Quill"
    color: Mn.bg
    font.family: Mn.fontSans
    font.pixelSize: Mn.fsMd
    font.weight: Mn.weightRegular
    palette.window: Mn.bg
    palette.windowText: Mn.ink
    palette.base: Mn.surface
    palette.text: Mn.ink
    palette.button: Mn.surface
    palette.buttonText: Mn.ink
    palette.highlight: Mn.accent
    palette.highlightedText: Mn.accentText
    palette.mid: Mn.lineStrong
    palette.dark: Mn.lineStrong

    property bool helpVisible: false
    property bool helpKeys: false
    readonly property bool editing: backend.hasDocument && editor !== null
    readonly property Item editor: pages.currentEditor
    readonly property bool selecting: editing && (editor?.hasSelection ?? false)
    readonly property bool canGoBack: Mn.openPopups.length > 0 || editing

    function showHelp(keys) {
        helpKeys = keys
        helpVisible = true
    }

    function goBack() {
        if (Mn.openPopups.length > 0)
            Mn.openPopups[Mn.openPopups.length - 1].close()
        else if (selecting)
            editor.clearSelection()
        else if (editing)
            backend.closeDocument()
    }

    function saveEverything() {
        tabs.flushAll()
        tabs.saveSession()
    }

    onClosing: close => {
        if (!Mn.android)
            return
        close.accepted = !canGoBack
        saveEverything()
        goBack()
    }

    Connections {
        target: Qt.application
        enabled: Mn.touch
        function onStateChanged() {
            if (Qt.application.state !== Qt.ApplicationActive)
                win.saveEverything()
        }
    }

    Binding {
        target: Mn
        property: "keyboardInset"
        when: Mn.touch
        value: Qt.inputMethod.visible ? platform.keyboardInset(Qt.inputMethod.keyboardRectangle, win.height, win.Screen.devicePixelRatio) : 0
    }

    TabShortcuts {}
    Shortcut { sequence: "Back"; context: Qt.ApplicationShortcut; enabled: Mn.touch && win.canGoBack; onActivated: win.goBack(); onActivatedAmbiguously: win.goBack() }

    Shortcut { sequences: ["?", "Shift+?"]; context: Qt.ApplicationShortcut; onActivated: win.helpVisible ? win.helpVisible = false : win.showHelp(true) }
    Shortcut { sequences: ["Q", StandardKey.Quit, "Ctrl+Q"]; context: Qt.ApplicationShortcut; onActivated: Qt.quit() }
    Shortcut { sequence: "Esc"; context: Qt.ApplicationShortcut; enabled: win.helpVisible && !Mn.touch; onActivated: win.helpVisible = false }
    Shortcut { sequence: "Esc"; context: Qt.ApplicationShortcut; enabled: Mn.touch && Mn.openPopups.length > 0; onActivated: win.goBack(); onActivatedAmbiguously: win.goBack() }
    Shortcut { sequence: "Esc"; context: Qt.ApplicationShortcut; enabled: !win.helpVisible && win.selecting && (!Mn.touch || Mn.openPopups.length === 0); onActivated: editor.clearSelection() }
    Shortcut { sequence: "Ctrl+D"; context: Qt.ApplicationShortcut; enabled: win.selecting; onActivated: editor.duplicateSelection() }
    Shortcut { sequences: [StandardKey.Open]; context: Qt.ApplicationShortcut; onActivated: backend.openPicker() }
    Shortcut { sequence: "Ctrl+Shift+N"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.addPage(editor.insertTemplate) }

    Shortcut { sequence: "P"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.tool = 0 }
    Shortcut { sequence: "H"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.tool = 1 }
    Shortcut { sequence: "E"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.tool = 2 }
    Shortcut { sequence: "L"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.selectLasso() }
    Shortcut { sequence: "K"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.tool = 4 }
    Shortcut { sequence: "1"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.selectColor(0) }
    Shortcut { sequence: "2"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.selectColor(1) }
    Shortcut { sequence: "3"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.selectColor(2) }
    Shortcut { sequence: "4"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.selectColor(3) }
    Shortcut { sequence: "5"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.selectColor(4) }
    Shortcut { sequences: [StandardKey.Undo]; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: backend.store.undo() }
    Shortcut { sequences: ["Ctrl+Shift+Z", "Ctrl+Y"]; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: backend.store.redo() }
    Shortcut { sequence: "Ctrl+E"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: backend.exportPdf() }
    Shortcut { sequence: "Ctrl+0"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.fitWidth() }
    Shortcut { sequences: ["Ctrl+=", "Ctrl++"]; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.zoomBy(1.25) }
    Shortcut { sequence: "Ctrl+-"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.zoomBy(0.8) }
    Shortcut { sequences: [StandardKey.Paste]; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.paste() }
    Shortcut { sequences: [StandardKey.Delete, "Backspace"]; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.deleteSelection() }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        Loader {
            id: strip
            z: 1
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            sourceComponent: Mn.touch ? touchStrip : tabStrip
        }

        Component {
            id: tabStrip
            TabStrip {}
        }

        Component {
            id: touchStrip
            TouchTabStrip {}
        }

        TabPages {
            id: pages
            clip: true
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: strip.bottom
            anchors.bottom: parent.bottom
            onHelpRequested: win.showHelp(false)
        }

        Toast {
            message: backend.statusMessage
        }

        Loader {
            readonly property bool wanted: fileBrowser !== null && fileBrowser.active
            anchors.fill: parent
            z: 10
            active: false
            onWantedChanged: active = active || wanted
            sourceComponent: FileBrowser {}
        }

        HelpLoader {
            shown: win.helpVisible && (win.helpKeys || !Mn.touch)
            sourceComponent: ShortcutOverlay {
                visible: false
                onDismissed: win.helpVisible = false
            }
        }

        HelpLoader {
            shown: win.helpVisible && !win.helpKeys && Mn.touch
            sourceComponent: TouchHelp {
                visible: false
                onDismissed: win.helpVisible = false
                onKeysRequested: win.helpKeys = true
            }
        }
    }

    component HelpLoader: Loader {
        id: helpLoader
        property bool shown: false
        anchors.fill: parent
        active: false
        onShownChanged: active = active || shown
        onLoaded: item.visible = Qt.binding(() => helpLoader.shown)
    }
}
