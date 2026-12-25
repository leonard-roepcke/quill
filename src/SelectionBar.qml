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
    property bool keepAspect: false
    signal aspectToggled()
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
    border.width: Mn.borderPopup
    opacity: visible || Mn.eink ? 1 : 0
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

        BarButton { iconPath: Icons.duplicate; tip: qsTr("Duplicate (Ctrl+D)"); onClicked: bar.duplicateRequested() }
        BarButton { iconPath: Icons.trash; tip: qsTr("Delete (Del)"); onClicked: bar.deleteRequested() }
        BarButton {
            visible: Mn.touch
            iconPath: Icons.aspect
            tip: qsTr("Keep proportions")
            active: bar.keepAspect
            onClicked: bar.aspectToggled()
        }
        ToolbarDivider {}
        BarButton { iconPath: Icons.close; tip: qsTr("Deselect (Esc)"); onClicked: bar.deselectRequested() }
    }
}
