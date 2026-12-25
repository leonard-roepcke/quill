import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: browser
    readonly property int rowHeight: 64
    readonly property int touchSize: 52
    property bool namingFolder: false
    visible: fileBrowser !== null && fileBrowser.active
    color: Mn.bg

    function turnPage(direction) {
        const page = Math.max(1, Math.floor(list.height / rowHeight)) * rowHeight
        const last = Math.max(0, list.contentHeight - list.height)
        list.contentY = Math.max(0, Math.min(last, list.contentY + direction * page))
    }

    function begin() {
        namingFolder = false
        if (!visible) {
            Mn.untrack(browser)
            return
        }
        Mn.track(browser)
        nameField.text = fileBrowser.fileName
        forceActiveFocus()
    }

    function close() {
        if (fileBrowser.overwriting)
            fileBrowser.declineOverwrite()
        else if (namingFolder)
            namingFolder = false
        else
            fileBrowser.cancel()
    }

    onVisibleChanged: begin()
    Component.onCompleted: begin()
    Component.onDestruction: Mn.untrack(browser)

    Keys.onPressed: event => {
        if (event.key !== Qt.Key_Escape && event.key !== Qt.Key_Back)
            return
        event.accepted = true
        close()
    }

    MouseArea {
        anchors.fill: parent
        hoverEnabled: Mn.hovers
        onWheel: wheel => wheel.accepted = true
    }

    Connections {
        target: fileBrowser
        function onFolderChanged() { list.positionViewAtBeginning() }
        function onFileNameChanged() {
            if (nameField.text !== fileBrowser.fileName)
                nameField.text = fileBrowser.fileName
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Mn.s4
        anchors.bottomMargin: Mn.s4 + Mn.keyboardInset
        spacing: Mn.s3
        enabled: browser.visible

        RowLayout {
            Layout.fillWidth: true
            spacing: Mn.s3
            Text {
                Layout.fillWidth: true
                text: !browser.visible ? "" : fileBrowser.saving ? qsTr("Save New Notebook")
                    : fileBrowser.mode === 2 ? qsTr("Insert image") : qsTr("Open PDF or Notebook")
                elide: Text.ElideRight
                color: Mn.ink
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsXl
                font.weight: Mn.weightSemibold
            }
            MnButton {
                implicitHeight: browser.touchSize
                secondary: true
                text: qsTr("Cancel")
                onClicked: fileBrowser.cancel()
            }
        }

        StorageAccessNotice {
            Layout.fillWidth: true
        }

        Flow {
            Layout.fillWidth: true
            spacing: Mn.s2
            Repeater {
                model: browser.visible ? fileBrowser.shortcuts : []
                MnButton {
                    required property var modelData
                    implicitHeight: browser.touchSize
                    secondary: true
                    text: modelData.name
                    onClicked: fileBrowser.enter(modelData.path)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Mn.s2
            IconButton {
                enabled: browser.visible && fileBrowser.canGoUp
                iconPath: "M15 6 L9 12 L15 18"
                onClicked: fileBrowser.goUp()
            }
            Text {
                Layout.fillWidth: true
                text: browser.visible ? fileBrowser.folderName : ""
                elide: Text.ElideMiddle
                color: Mn.ink
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsLg
                font.weight: Mn.weightMedium
            }
            MnButton {
                implicitHeight: browser.touchSize
                visible: browser.visible && fileBrowser.saving && !browser.namingFolder
                secondary: true
                text: qsTr("New folder")
                onClicked: {
                    folderField.text = ""
                    browser.namingFolder = true
                    folderField.forceActiveFocus()
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: browser.namingFolder
            spacing: Mn.s2
            MnField {
                id: folderField
                Layout.fillWidth: true
                placeholderText: qsTr("Folder name")
                onAccepted: createButton.clicked()
            }
            MnButton {
                id: createButton
                implicitHeight: browser.touchSize
                text: qsTr("Create")
                onClicked: if (fileBrowser.createFolder(folderField.text)) browser.namingFolder = false
            }
        }

        Text {
            Layout.fillWidth: true
            visible: text.length > 0
            text: browser.visible ? fileBrowser.error : ""
            wrapMode: Text.WordWrap
            color: Mn.danger
            font.family: Mn.fontSans
            font.pixelSize: Mn.fsMd
        }

        Rectangle {
            Layout.fillWidth: true
            Layout.fillHeight: true
            radius: Mn.r
            color: Mn.surface
            border.width: Mn.border
            border.color: Mn.line

            ListView {
                id: list
                anchors.fill: parent
                anchors.margins: Mn.border
                clip: true
                model: browser.visible ? fileBrowser : null
                boundsBehavior: Flickable.StopAtBounds
                flickDeceleration: 100000
                ScrollBar.vertical: MnScrollBar {}
                reuseItems: true
                delegate: EntryRow {}
            }
            Text {
                anchors.centerIn: parent
                visible: list.count === 0
                text: qsTr("Nothing to open here")
                color: Mn.muted
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsMd
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Mn.s2
            MnField {
                id: nameField
                Layout.fillWidth: true
                visible: browser.visible && fileBrowser.saving
                onTextEdited: fileBrowser.fileName = text
                onAccepted: fileBrowser.save()
            }
            Text {
                Layout.fillWidth: true
                visible: !nameField.visible
                readonly property int visibleRows: Math.max(1, Math.floor(list.height / browser.rowHeight))
                text: "%1 / %2".arg(Math.ceil(list.contentY / (visibleRows * browser.rowHeight)) + 1)
                    .arg(Math.max(1, Math.ceil(list.count / visibleRows)))
                color: Mn.muted
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsMd
            }
            IconButton {
                enabled: !list.atYBeginning
                iconPath: "M6 15 L12 9 L18 15"
                onClicked: browser.turnPage(-1)
            }
            IconButton {
                enabled: !list.atYEnd
                iconPath: "M6 9 L12 15 L18 9"
                onClicked: browser.turnPage(1)
            }
            MnButton {
                implicitHeight: browser.touchSize
                visible: nameField.visible
                text: qsTr("Create")
                onClicked: fileBrowser.save()
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: browser.visible && fileBrowser.overwriting
        color: Mn.backdrop
        MouseArea {
            anchors.fill: parent
            onClicked: fileBrowser.declineOverwrite()
        }
        Rectangle {
            anchors.centerIn: parent
            width: Math.min(440, parent.width - 2 * Mn.s4)
            height: question.implicitHeight + 2 * Mn.s5
            radius: Mn.rLg
            color: Mn.surface
            border.width: Mn.borderStrong
            border.color: Mn.lineStrong
            MouseArea { anchors.fill: parent }
            ColumnLayout {
                id: question
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: Mn.s5
                spacing: Mn.s4
                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("%1 already exists. Replace it? Its notes are lost.").arg(browser.visible ? fileBrowser.fileName : "")
                    color: Mn.ink
                    font.family: Mn.fontSans
                    font.pixelSize: Mn.fsLg
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: Mn.s2
                    MnButton {
                        implicitHeight: browser.touchSize
                        text: qsTr("Keep it")
                        onClicked: fileBrowser.declineOverwrite()
                    }
                    Item { Layout.fillWidth: true }
                    MnButton {
                        implicitHeight: browser.touchSize
                        secondary: true
                        text: qsTr("Replace")
                        onClicked: fileBrowser.confirmOverwrite()
                    }
                }
            }
        }
    }

    component IconButton: AbstractButton {
        id: iconButton
        property string iconPath: ""
        implicitWidth: browser.touchSize
        implicitHeight: browser.touchSize
        opacity: enabled ? 1 : Mn.disabledOpacity
        background: Rectangle {
            radius: Mn.r
            color: "transparent"
            border.width: Mn.borderStrong
            border.color: Mn.eink && !iconButton.enabled ? Mn.disabled : Mn.lineStrong
        }
        contentItem: IconGlyph {
            path: iconButton.iconPath
            color: Mn.eink && !iconButton.enabled ? Mn.disabled : Mn.ink
        }
    }

    component EntryRow: AbstractButton {
        id: row
        required property int index
        required property string name
        required property string detail
        required property bool isFolder
        width: ListView.view.width
        height: browser.rowHeight
        onClicked: fileBrowser.choose(index)
        background: Rectangle {
            color: row.pressed ? Mn.hover : "transparent"
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.leftMargin: Mn.s4
                anchors.rightMargin: Mn.s4
                height: Mn.border
                color: Mn.line
            }
        }
        contentItem: RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Mn.s4
            anchors.rightMargin: Mn.s4
            spacing: Mn.s3
            IconGlyph {
                Layout.preferredWidth: 24
                Layout.preferredHeight: 24
                path: row.isFolder ? "M3 7 V19 H21 V9 H12 L10 7 Z" : "M6 3 H14 L18 7 V21 H6 Z"
                color: Mn.ink
            }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    Layout.fillWidth: true
                    text: row.name
                    elide: Text.ElideMiddle
                    color: Mn.ink
                    font.family: Mn.fontSans
                    font.pixelSize: Mn.fsBase
                    font.weight: Mn.weightMedium
                }
                Text {
                    Layout.fillWidth: true
                    visible: row.detail.length > 0
                    text: row.detail
                    color: Mn.muted
                    font.family: Mn.fontSans
                    font.pixelSize: Mn.fsSm
                }
            }
        }
    }
}
