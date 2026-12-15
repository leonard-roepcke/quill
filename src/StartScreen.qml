import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Item {
    id: start

    function fileName(path) {
        return path.substring(path.lastIndexOf("/") + 1)
    }

    function folderName(path) {
        return path.substring(0, path.lastIndexOf("/")).replace(/^\/home\/[^\/]+/, "~")
    }

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(520, parent.width - 48)
        spacing: 18

        Label {
            text: "Quill"
            font.pixelSize: 34
            font.weight: Font.DemiBold
            color: "#f0f0f0"
        }

        Button {
            Layout.fillWidth: true
            text: qsTr("Open PDF or notebook")
            highlighted: true
            Material.roundedScale: theme.radius
            onClicked: backend.openPicker()
            contentItem: Label {
                text: parent.text
                font: parent.font
                color: theme.accentForeground
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }

        Label {
            text: qsTr("New notebook")
            color: "#9a9aa2"
            font.pixelSize: 13
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Repeater {
                model: [qsTr("Blank"), qsTr("Lined"), qsTr("Grid")]
                Button {
                    required property string modelData
                    required property int index
                    Layout.fillWidth: true
                    text: modelData
                    Material.roundedScale: theme.radius
                    onClicked: backend.newNotebook(index)
                }
            }
        }

        Label {
            visible: backend.recentFiles.length > 0
            text: qsTr("Recent")
            color: "#9a9aa2"
            font.pixelSize: 13
        }

        ListView {
            id: recentList
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 320)
            visible: backend.recentFiles.length > 0
            clip: true
            model: backend.recentFiles
            delegate: ItemDelegate {
                required property string modelData
                width: recentList.width
                onClicked: backend.open(modelData)
                contentItem: Column {
                    spacing: 2
                    Label {
                        width: parent.width
                        text: start.fileName(modelData)
                        elide: Text.ElideMiddle
                        color: "#ececec"
                    }
                    Label {
                        width: parent.width
                        text: start.folderName(modelData)
                        elide: Text.ElideMiddle
                        color: "#7a7a82"
                        font.pixelSize: 12
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Press ? for shortcuts")
            color: "#6a6a72"
            font.pixelSize: 12
        }
    }
}
