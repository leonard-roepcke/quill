import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

BarButton {
    id: button
    required property var editor
    signal helpRequested()
    iconPath: Icons.menu
    tip: qsTr("More")
    active: menu.opened
    onClicked: menu.toggle()

    Rectangle {
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Mn.s2
        width: 10
        height: 10
        radius: 5
        visible: syncFolder.isGit && syncFolder.state !== 0 && syncFolder.state !== 3
        color: button.active ? Mn.activeInk : Mn.warning
    }

    PopupLoader {
        id: menu
        sourceComponent: MnPopup {
            id: popup
            parent: button
            y: button.height + Mn.s2
            x: button.width - width

            function run(action) {
                popup.close()
                action()
            }

            contentItem: ColumnLayout {
                spacing: 0

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Mn.s1
                    BarButton { iconPath: Icons.minus; tip: qsTr("Zoom out"); onClicked: button.editor.zoomBy(0.8) }
                    Text {
                        Layout.minimumWidth: 48
                        horizontalAlignment: Text.AlignHCenter
                        text: Math.round(button.editor.zoom * 100) + " %"
                        color: Mn.ink
                        font.family: Mn.fontSans
                        font.pixelSize: Mn.fsMd
                        font.weight: Mn.weightMedium
                    }
                    BarButton { iconPath: Icons.plus; tip: qsTr("Zoom in"); onClicked: button.editor.zoomBy(1.25) }
                    MnButton {
                        Layout.leftMargin: Mn.s2
                        Layout.fillWidth: true
                        secondary: true
                        text: qsTr("Fit width")
                        onClicked: popup.run(() => button.editor.fitWidth())
                    }
                }
                MenuLine {}
                MenuRow {
                    Layout.fillWidth: true
                    text: qsTr("Open PDF or notebook")
                    iconPath: Icons.open
                    onClicked: popup.run(() => backend.openPicker())
                }
                MenuRow {
                    Layout.fillWidth: true
                    text: qsTr("Paste image")
                    iconPath: Icons.duplicate
                    onClicked: popup.run(() => button.editor.paste())
                }
                MenuRow {
                    Layout.fillWidth: true
                    visible: fileBrowser !== null
                    text: qsTr("Insert image")
                    iconPath: Icons.image
                    onClicked: popup.run(() => fileBrowser.chooseImage())
                }
                MenuRow {
                    Layout.fillWidth: true
                    text: qsTr("Export PDF")
                    iconPath: Icons.exportPdf
                    enabled: !backend.exporting
                    onClicked: popup.run(() => backend.exportPdf())
                }
                MenuRow {
                    Layout.fillWidth: true
                    visible: documentShare.available
                    text: qsTr("Share PDF")
                    iconPath: Icons.share
                    enabled: !backend.exporting
                    onClicked: popup.run(() => documentShare.exportAndShare(backend))
                }
                MenuLine {}
                SyncIndicator {
                    Layout.leftMargin: Mn.s3
                    Layout.topMargin: Mn.s1
                    Layout.bottomMargin: Mn.s1
                }
                MenuRow {
                    Layout.fillWidth: true
                    visible: syncFolder.isGit
                    text: qsTr("Sync now")
                    iconPath: Icons.sync
                    onClicked: popup.run(() => syncFolder.syncNow())
                }
                MenuRow {
                    Layout.fillWidth: true
                    text: qsTr("Notes folder…")
                    iconPath: Icons.folder
                    onClicked: popup.run(() => settings.open())
                }
                MenuLine {}
                MenuRow {
                    Layout.fillWidth: true
                    text: qsTr("Help")
                    iconPath: Icons.help
                    onClicked: popup.run(() => button.helpRequested())
                }
            }
        }
    }

    PopupLoader {
        id: settings
        sourceComponent: SyncSettings { anchorItem: button }
    }

    component MenuLine: Rectangle {
        Layout.fillWidth: true
        Layout.topMargin: Mn.s1
        Layout.bottomMargin: Mn.s1
        implicitHeight: Mn.border
        color: Mn.line
    }
}
