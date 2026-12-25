import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

BarButton {
    id: button
    iconPath: Icons.more
    tip: menu.opened ? "" : qsTr("More")
    active: menu.opened
    onClicked: menu.toggle()

    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 6
        width: 8
        height: 8
        radius: 4
        visible: syncFolder.isGit && syncFolder.state !== 0
        color: dot.tint
        border.width: 1.5
        border.color: Mn.surface
    }

    SyncIndicator {
        id: dot
        visible: false
    }

    PopupLoader {
        id: menu
        sourceComponent: MnPopup {
            id: popup
            parent: button
            y: button.height + Mn.s3
            x: Math.round(button.width - width + Mn.s3)

            contentItem: ColumnLayout {
                spacing: Mn.s1
                SyncIndicator {
                    Layout.margins: Mn.s3
                }
                MenuRow {
                    Layout.fillWidth: true
                    visible: syncFolder.isGit
                    text: qsTr("Sync now")
                    iconPath: Icons.sync
                    onClicked: {
                        syncFolder.syncNow()
                        popup.close()
                    }
                }
                MenuRow {
                    Layout.fillWidth: true
                    text: qsTr("Notes folder…")
                    iconPath: Icons.folder
                    onClicked: {
                        popup.close()
                        settings.open()
                    }
                }
            }
        }
    }

    PopupLoader {
        id: settings
        sourceComponent: SyncSettings { anchorItem: button }
    }
}
