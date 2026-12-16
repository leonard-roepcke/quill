import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: bar
    signal settingsRequested()
    implicitHeight: Math.max(60, row.implicitHeight + 2 * Mn.s3)
    radius: Mn.r
    color: Mn.surface
    border.width: Mn.border
    border.color: Mn.line

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.leftMargin: Mn.s4
        anchors.rightMargin: Mn.s2
        spacing: Mn.s3

        IconGlyph {
            Layout.preferredWidth: 20
            Layout.preferredHeight: 20
            path: "M3 7 V19 H21 V9 H12 L10 7 Z"
            color: Mn.muted
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                Layout.fillWidth: true
                text: syncFolder.folder.replace(/^\/home\/[^\/]+/, "~")
                elide: Text.ElideMiddle
                color: Mn.ink
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsMd
                font.weight: Mn.weightMedium
            }
            SyncIndicator {}
        }
        MnButton {
            secondary: true
            text: qsTr("Change")
            onClicked: bar.settingsRequested()
        }
    }
}
