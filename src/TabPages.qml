import QtQuick

Item {
    id: pages
    readonly property Item currentEditor: {
        const page = repeater.count > 0 ? repeater.itemAt(tabs.currentIndex) : null
        return page ? page.editor : null
    }

    Repeater {
        id: repeater
        model: tabs

        Item {
            readonly property Item editor: editorView
            width: pages.width
            height: pages.height
            visible: index === tabs.currentIndex

            StartScreen {
                anchors.fill: parent
                visible: !backend.hasDocument
            }

            EditorView {
                id: editorView
                anchors.fill: parent
                visible: backend.hasDocument
            }
        }
    }
}
