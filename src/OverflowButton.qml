import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

BarButton {
    id: button
    iconPath: "M5 12 H5.01 M12 12 H12.01 M19 12 H19.01"
    tip: menu.opened ? "" : qsTr("More")
    active: menu.opened
    onClicked: menu.opened ? menu.close() : menu.open()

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

    MnPopup {
        id: menu
        y: button.height + Mn.s3
        x: Math.round(button.width - width + Mn.s3)
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent

        contentItem: ColumnLayout {
            spacing: Mn.s1
            SyncIndicator {
                Layout.margins: Mn.s3
            }
            MenuRow {
                Layout.fillWidth: true
                visible: syncFolder.isGit
                text: qsTr("Sync now")
                iconPath: "M4 12 A8 8 0 0 1 18 7 M18 3 V7 H14 M20 12 A8 8 0 0 1 6 17 M6 21 V17 H10"
                onClicked: {
                    syncFolder.syncNow()
                    menu.close()
                }
            }
            MenuRow {
                Layout.fillWidth: true
                text: qsTr("Notes folder…")
                iconPath: "M3 7 V19 H21 V9 H12 L10 7 Z"
                onClicked: {
                    menu.close()
                    settings.open()
                }
            }
        }
    }

    SyncSettings {
        id: settings
        anchorItem: button
    }
}
