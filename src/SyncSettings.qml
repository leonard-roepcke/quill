import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

MnPopup {
    id: settings
    property Item anchorItem: null
    readonly property Item windowContent: anchorItem && anchorItem.Window.window ? anchorItem.Window.window.contentItem : null
    parent: windowContent
    x: parent ? Math.round((parent.width - width) / 2) : 0
    y: parent ? Math.max(0, Math.round((parent.height - Mn.keyboardInset - height) / 3)) : 0
    width: parent ? Math.min(480, parent.width - 2 * Mn.s4) : 480
    padding: Mn.s5
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    onAboutToShow: folderField.text = syncFolder.folder

    Overlay.modal: Rectangle { color: Mn.backdrop }

    function save() {
        syncFolder.setFolder(folderField.text)
        folderField.text = syncFolder.folder
    }

    contentItem: ColumnLayout {
        spacing: 0

        Text {
            text: qsTr("Notes folder")
            color: Mn.ink
            font.family: Mn.fontSans
            font.pixelSize: Mn.fsXl
            font.weight: Mn.weightSemibold
            font.letterSpacing: Mn.fsXl * Mn.headingTracking
        }
        Text {
            Layout.topMargin: Mn.s2
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("New notebooks and imported PDFs are stored here; originals are never touched. If the folder is a git repository, changes are committed and pushed automatically.")
            color: Mn.muted
            font.family: Mn.fontSans
            font.pixelSize: Mn.fsMd
            lineHeight: 1.15
        }
        TextField {
            id: folderField
            Layout.topMargin: Mn.s4
            Layout.fillWidth: true
            Layout.preferredHeight: Mn.controlH
            leftPadding: Mn.s3
            rightPadding: Mn.s3
            color: Mn.ink
            font.family: Mn.fontMono
            font.pixelSize: Mn.fsSm
            selectByMouse: true
            placeholderText: syncFolder.defaultFolder
            placeholderTextColor: Mn.placeholder
            background: Rectangle {
                radius: Mn.rSm
                color: Mn.surface2
                border.width: folderField.activeFocus ? Mn.focusWidth : Mn.border
                border.color: folderField.activeFocus ? Mn.focus : Mn.line
            }
            onAccepted: settings.save()
        }
        SyncIndicator {
            Layout.topMargin: Mn.s3
        }
        Text {
            Layout.topMargin: Mn.s2
            Layout.fillWidth: true
            visible: syncFolder.lastError.length > 0
            wrapMode: Text.WordWrap
            text: syncFolder.lastError
            color: Mn.danger
            font.family: Mn.fontSans
            font.pixelSize: Mn.fsSm
        }
        GridLayout {
            id: actions
            readonly property bool stacked: Mn.touch && settings.width < 470
            columns: stacked ? 2 : 5
            Layout.topMargin: Mn.s5
            Layout.fillWidth: true
            columnSpacing: Mn.s2
            rowSpacing: Mn.s2
            MnButton {
                Layout.fillWidth: actions.stacked
                secondary: true
                text: qsTr("Default")
                onClicked: folderField.text = syncFolder.defaultFolder
            }
            MnButton {
                Layout.fillWidth: actions.stacked
                secondary: true
                visible: syncFolder.isGit
                text: qsTr("Sync now")
                onClicked: syncFolder.syncNow()
            }
            Item { visible: !actions.stacked; Layout.fillWidth: true }
            MnButton {
                Layout.fillWidth: actions.stacked
                secondary: true
                text: qsTr("Close")
                onClicked: settings.close()
            }
            MnButton {
                Layout.fillWidth: actions.stacked
                text: qsTr("Save")
                onClicked: {
                    settings.save()
                    settings.close()
                }
            }
        }
    }
}
