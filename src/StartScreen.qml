import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: start
    color: Mn.bg
    signal helpRequested()

    function fileName(path) {
        return path.substring(path.lastIndexOf("/") + 1)
    }

    function folderName(path) {
        return path.substring(0, path.lastIndexOf("/")).replace(/^\/home\/[^\/]+/, "~")
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, column.implicitHeight + 2 * Mn.s7)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: MnScrollBar {}
        Binding on maximumFlickVelocity { when: Mn.eink; value: 1 }

        ColumnLayout {
            id: column
            anchors.centerIn: parent
            width: Math.min(560, scroller.width - 2 * Mn.s5)
            spacing: 0

            Text {
                text: "Quill"
                color: Mn.ink
                font.family: Mn.fontSans
                font.pixelSize: Mn.fs2xl
                font.weight: Mn.weightSemibold
                font.letterSpacing: Mn.fs2xl * Mn.displayTracking
            }

            Text {
                Layout.topMargin: Mn.s1
                Layout.fillWidth: true
                text: qsTr("Annotate PDFs and write notes by hand")
                color: Mn.muted
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsMd
                wrapMode: Text.WordWrap
            }

            StorageAccessNotice {
                Layout.topMargin: Mn.s5
                Layout.fillWidth: true
            }

            MnButton {
                Layout.topMargin: Mn.s5
                Layout.fillWidth: true
                large: true
                text: qsTr("Open PDF or notebook")
                onClicked: backend.openPicker()
            }

            SectionLabel {
                Layout.topMargin: Mn.s6
                text: qsTr("New notebook")
            }

            RowLayout {
                Layout.topMargin: Mn.s3
                Layout.fillWidth: true
                spacing: Mn.s3
                Repeater {
                    model: [qsTr("Blank"), qsTr("Lined"), qsTr("Grid"), qsTr("Dotted")]
                    TemplateCard {
                        required property string modelData
                        required property int index
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        title: modelData
                        template: index
                        onClicked: backend.newNotebook(index)
                    }
                }
            }

            SectionLabel {
                Layout.topMargin: Mn.s6
                visible: backend.recentFiles.length > 0
                text: qsTr("Recent")
            }

            Rectangle {
                Layout.topMargin: Mn.s3
                Layout.fillWidth: true
                implicitHeight: recentColumn.implicitHeight
                visible: backend.recentFiles.length > 0
                radius: Mn.r
                color: Mn.surface
                border.width: Mn.border
                border.color: Mn.line

                Column {
                    id: recentColumn
                    width: parent.width
                    Repeater {
                        model: backend.recentFiles
                        RecentRow {
                            required property string modelData
                            required property int index
                            width: recentColumn.width
                            title: start.fileName(modelData)
                            folder: start.folderName(modelData)
                            first: index === 0
                            last: index === backend.recentFiles.length - 1
                            onClicked: backend.open(modelData)
                        }
                    }
                }
            }

            FolderBar {
                Layout.topMargin: Mn.s6
                Layout.fillWidth: true
                onSettingsRequested: syncSettings.open()
            }

            MnButton {
                Layout.topMargin: Mn.s4
                Layout.alignment: Qt.AlignHCenter
                visible: Mn.touch
                secondary: true
                text: qsTr("Help")
                onClicked: start.helpRequested()
            }

            Text {
                Layout.topMargin: Mn.s4
                Layout.fillWidth: true
                visible: !Mn.touch
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("Press ? for shortcuts")
                color: Mn.muted
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsXs
            }
        }
    }

    PopupLoader {
        id: syncSettings
        sourceComponent: SyncSettings { anchorItem: start }
    }

    component SectionLabel: Text {
        color: Mn.muted
        font.family: Mn.fontSans
        font.pixelSize: Mn.fsSm
        font.weight: Mn.weightMedium
    }

    component TemplateCard: AbstractButton {
        id: card
        property string title: ""
        property int template: 0
        implicitHeight: 148
        hoverEnabled: Mn.hovers

        background: Rectangle {
            radius: Mn.r
            color: Mn.surface
            border.width: card.visualFocus ? Mn.focusWidth : Mn.border
            border.color: card.visualFocus ? Mn.focus : card.hovered ? Mn.lineStrong : Mn.line
            Behavior on border.color { ColorAnimation { duration: Mn.fast } }
        }
        contentItem: Item {
            PagePreview {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.topMargin: Mn.s4
                template: card.template
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Mn.s3
                text: card.title
                color: Mn.ink
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsMd
                font.weight: Mn.weightMedium
            }
        }
    }

    component PagePreview: Rectangle {
        id: page
        property int template: 0
        width: 64
        height: 84
        radius: Mn.rXs - 2
        color: Mn.dark ? Mn.surface2 : Mn.bg
        border.width: Mn.border
        border.color: Mn.line
        clip: true

        Repeater {
            model: page.template === 1 ? 7 : 0
            Rectangle {
                required property int index
                x: Mn.s2
                y: 14 + index * 10
                width: page.width - 2 * Mn.s2
                height: 1
                color: Mn.lineStrong
                opacity: Mn.eink ? 1 : 0.6
            }
        }
        Repeater {
            model: page.template === 2 ? 9 : 0
            Rectangle {
                required property int index
                x: 0
                y: 4 + index * 9
                width: page.width
                height: 1
                color: Mn.lineStrong
                opacity: Mn.eink ? 1 : 0.45
            }
        }
        Repeater {
            model: page.template === 2 ? 7 : 0
            Rectangle {
                required property int index
                x: 5 + index * 9
                y: 0
                width: 1
                height: page.height
                color: Mn.lineStrong
                opacity: Mn.eink ? 1 : 0.45
            }
        }
        Repeater {
            model: page.template === 3 ? 7 * 9 : 0
            Rectangle {
                required property int index
                x: 4 + (index % 7) * 9
                y: 4 + Math.floor(index / 7) * 9
                width: 2
                height: 2
                radius: 1
                color: Mn.lineStrong
            }
        }
    }

    component RecentRow: AbstractButton {
        id: row
        property string title: ""
        property string folder: ""
        property bool first: false
        property bool last: false
        implicitHeight: Math.max(60, texts.implicitHeight + 2 * Mn.s3)
        hoverEnabled: Mn.hovers

        background: Item {
            Rectangle {
                anchors.fill: parent
                anchors.margins: Mn.border
                radius: row.first || row.last ? Mn.r - 1 : 0
                color: row.hovered ? Mn.hover : "transparent"
                Rectangle {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: Math.min(parent.radius, parent.height / 2)
                    anchors.top: row.first ? undefined : parent.top
                    anchors.bottom: row.first ? parent.bottom : undefined
                    visible: row.first !== row.last
                    color: parent.color
                }
                Behavior on color { ColorAnimation { duration: Mn.fast } }
            }
            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.leftMargin: Mn.s4
                anchors.rightMargin: Mn.s4
                height: Mn.border
                visible: !row.last
                color: Mn.line
            }
        }
        contentItem: Item {
            Column {
                id: texts
                anchors.left: parent.left
                anchors.right: chevron.left
                anchors.leftMargin: Mn.s4
                anchors.rightMargin: Mn.s3
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    text: row.title
                    elide: Text.ElideMiddle
                    color: Mn.ink
                    font.family: Mn.fontSans
                    font.pixelSize: Mn.fsMd
                    font.weight: Mn.weightMedium
                }
                Text {
                    width: parent.width
                    text: row.folder
                    elide: Text.ElideMiddle
                    color: Mn.muted
                    font.family: Mn.fontSans
                    font.pixelSize: Mn.fsSm
                }
            }
            IconGlyph {
                id: chevron
                anchors.right: parent.right
                anchors.rightMargin: Mn.s4
                anchors.verticalCenter: parent.verticalCenter
                width: 18
                height: 18
                path: "M9 6 L15 12 L9 18"
                color: row.hovered ? Mn.ink : Mn.muted
            }
        }
    }
}
