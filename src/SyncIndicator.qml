import QtQuick

Row {
    id: indicator
    property bool showLabel: true
    readonly property int syncState: syncFolder.state
    readonly property bool git: syncFolder.isGit
    readonly property color tint: !git ? Mn.lineStrong
        : syncState === 1 ? Mn.warning
        : syncState === 2 ? Mn.info
        : syncState === 3 ? Mn.success
        : syncState === 4 ? Mn.danger
        : Mn.muted
    readonly property string label: !git ? qsTr("Local folder · no git sync")
        : syncState === 1 ? qsTr("Changes waiting to sync")
        : syncState === 2 ? qsTr("Syncing…")
        : syncState === 3 ? qsTr("Synced")
        : syncState === 4 ? qsTr("Sync failed")
        : qsTr("Git sync on")
    spacing: Mn.s2

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: Mn.s2
        height: Mn.s2
        radius: width / 2
        color: indicator.tint
        SequentialAnimation on opacity {
            running: !Mn.eink && indicator.git && indicator.syncState === 2
            loops: Animation.Infinite
            onRunningChanged: if (!running) parent.opacity = 1
            NumberAnimation { to: 0.3; duration: Mn.slow }
            NumberAnimation { to: 1; duration: Mn.slow }
        }
    }
    Text {
        anchors.verticalCenter: parent.verticalCenter
        visible: indicator.showLabel
        text: indicator.label
        color: Mn.muted
        font.family: Mn.fontSans
        font.pixelSize: Mn.fsSm
    }
}
