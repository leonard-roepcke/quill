import QtQuick

Item {
    id: pages
    readonly property Item currentEditor: {
        const page = repeater.count > 0 ? repeater.itemAt(tabs.currentIndex) : null
        return page ? page.editor : null
    }
    signal helpRequested()

    Repeater {
        id: repeater
        model: tabs

        Item {
            id: page
            readonly property bool current: index === tabs.currentIndex
            readonly property Item editor: editorLoader.item
            property bool visited: false
            Component.onCompleted: visited = current
            onCurrentChanged: visited = visited || current
            width: pages.width
            height: pages.height
            visible: current

            Loader {
                anchors.fill: parent
                active: page.visited && !backend.hasDocument
                sourceComponent: StartScreen { onHelpRequested: pages.helpRequested() }
            }

            Loader {
                id: editorLoader
                property bool wanted: page.visited && backend.hasDocument
                anchors.fill: parent
                active: false
                visible: backend.hasDocument
                Component.onCompleted: active = wanted
                onWantedChanged: active = active || wanted
                sourceComponent: EditorView { onHelpRequested: pages.helpRequested() }
            }
        }
    }
}
