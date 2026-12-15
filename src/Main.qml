import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

ApplicationWindow {
    id: win
    width: 1200
    height: 860
    minimumWidth: 640
    minimumHeight: 460
    visible: true
    title: backend.hasDocument ? backend.title + " – Quill" : "Quill"
    color: "#0e0e10"

    Material.theme: Material.Dark
    Material.accent: theme.accent
    Material.roundedScale: theme.radius

    property bool helpVisible: false
    readonly property bool editing: backend.hasDocument

    Shortcut { sequences: ["?", "Shift+?"]; context: Qt.ApplicationShortcut; onActivated: win.helpVisible = !win.helpVisible }
    Shortcut { sequences: ["Q", StandardKey.Quit, "Ctrl+Q"]; context: Qt.ApplicationShortcut; onActivated: Qt.quit() }
    Shortcut { sequence: "Esc"; context: Qt.ApplicationShortcut; enabled: win.helpVisible; onActivated: win.helpVisible = false }
    Shortcut { sequences: [StandardKey.Open]; context: Qt.ApplicationShortcut; onActivated: backend.openPicker() }
    Shortcut { sequence: "Ctrl+N"; context: Qt.ApplicationShortcut; onActivated: backend.newNotebook(1) }

    Shortcut { sequence: "P"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.tool = 0 }
    Shortcut { sequence: "H"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.tool = 1 }
    Shortcut { sequence: "E"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.tool = 2 }
    Shortcut { sequence: "L"; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.tool = 3 }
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
    Shortcut { sequences: [StandardKey.Delete, "Backspace"]; context: Qt.ApplicationShortcut; enabled: win.editing; onActivated: editor.deleteSelection() }

    Item {
        anchors.fill: parent
        LayoutMirroring.enabled: Qt.application.layoutDirection === Qt.RightToLeft
        LayoutMirroring.childrenInherit: true

        StartScreen {
            anchors.fill: parent
            visible: !win.editing
        }

        EditorView {
            id: editor
            anchors.fill: parent
            visible: win.editing
        }

        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 16
            visible: backend.statusMessage.length > 0
            width: status.implicitWidth + 28
            height: status.implicitHeight + 14
            radius: theme.radius
            color: "#1b1b1f"
            border.color: "#2c2c32"
            Label {
                id: status
                anchors.centerIn: parent
                text: backend.statusMessage
                color: "#e6e6e6"
            }
        }

        ShortcutOverlay {
            anchors.fill: parent
            visible: win.helpVisible
            onDismissed: win.helpVisible = false
        }
    }
}
