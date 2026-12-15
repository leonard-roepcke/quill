import QtQuick
import QtQuick.Layouts

Rectangle {
    id: bar
    required property rect target
    property real topLimit: Mn.s2
    readonly property real gap: Mn.s2
    readonly property real wantedY: target.y - height - gap
    readonly property bool fitsAbove: wantedY >= topLimit
    readonly property real wantedX: target.x + target.width / 2 - width / 2
    readonly property var icons: ({
        duplicate: "M9 9 H19 V19 H9 Z M5 15 V5 H15",
        trash: "M5 7 H19 M10 7 V4 H14 V7 M7 7 L8 20 H16 L17 7 M10 11 V16 M14 11 V16",
        close: "M7 7 L17 17 M17 7 L7 17"
    })
    signal duplicateRequested()
    signal deleteRequested()
    signal deselectRequested()

    x: Math.max(Mn.s2, Math.min(wantedX, (parent ? parent.width : 0) - width - Mn.s2))
    y: fitsAbove ? wantedY : Math.min(target.y + target.height + gap, (parent ? parent.height : 0) - height - Mn.s2)
    implicitWidth: row.implicitWidth + 2 * Mn.s1 + 4
    implicitHeight: Mn.controlHSm + 2 * Mn.s1
    radius: height / 2
    color: Mn.surface
    border.color: Mn.line
    border.width: Mn.border
    opacity: visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Mn.fast } }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
    }

    MnShadow {
        anchors.fill: parent
        radius: bar.radius
        z: -1
    }

    RowLayout {
        id: row
        anchors.centerIn: parent
        spacing: 2

        BarButton { iconPath: bar.icons.duplicate; tip: qsTr("Duplicate (Ctrl+D)"); onClicked: bar.duplicateRequested() }
        BarButton { iconPath: bar.icons.trash; tip: qsTr("Delete (Del)"); onClicked: bar.deleteRequested() }
        ToolbarDivider {}
        BarButton { iconPath: bar.icons.close; tip: qsTr("Deselect (Esc)"); onClicked: bar.deselectRequested() }
    }
}
