import QtQuick
import QtQuick.Layouts

Rectangle {
    id: notice
    visible: !storageAccess.granted
    implicitHeight: visible ? column.implicitHeight + 2 * Mn.s4 : 0
    radius: Mn.r
    color: Mn.surface
    border.width: Mn.borderStrong
    border.color: Mn.warning

    ColumnLayout {
        id: column
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Mn.s4
        spacing: Mn.s2

        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Quill needs access to your files")
            color: Mn.ink
            font.family: Mn.fontSans
            font.pixelSize: Mn.fsLg
            font.weight: Mn.weightSemibold
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: qsTr("Notes are saved beside your PDFs in shared storage. Allow access to all files, then come back; your tabs open again.")
            color: Mn.muted
            font.family: Mn.fontSans
            font.pixelSize: Mn.fsMd
            lineHeight: 1.15
        }
        MnButton {
            Layout.topMargin: Mn.s2
            implicitHeight: Mn.controlHLg
            text: qsTr("Allow access")
            onClicked: storageAccess.request()
        }
    }
}
