import QtQuick

Item {
    id: toast
    property string message: ""
    property string shown: ""
    property bool expired: false
    readonly property bool active: message.length > 0 && !expired
    anchors.horizontalCenter: parent.horizontalCenter
    anchors.bottom: parent.bottom
    anchors.bottomMargin: Mn.s5 - (active ? 0 : Mn.s2)
    width: Math.min(row.implicitWidth + Mn.s4 + Mn.s4, parent.width - 2 * Mn.s4)
    height: Mn.eink ? label.implicitHeight + 2 * Mn.s2 : Math.max(Mn.controlH, label.implicitHeight + 2 * Mn.s3)
    opacity: active ? 1 : 0
    visible: opacity > 0
    onMessageChanged: {
        expired = false
        if (message.length > 0)
            shown = message
    }

    Timer {
        interval: 1800
        running: Mn.eink && toast.active
        onTriggered: toast.expired = true
    }

    Behavior on opacity { NumberAnimation { duration: toast.active ? Mn.med : Mn.fast; easing.type: Easing.Bezier; easing.bezierCurve: Mn.ease } }
    Behavior on anchors.bottomMargin { NumberAnimation { duration: Mn.med; easing.type: Easing.Bezier; easing.bezierCurve: Mn.ease } }

    MnShadow {
        anchors.fill: parent
        radius: Mn.r
    }

    Rectangle {
        anchors.fill: parent
        radius: Mn.r
        color: Mn.ink

        Row {
            id: row
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: Mn.s4
            spacing: Mn.s3
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: Mn.s2
                height: Mn.s2
                radius: Mn.s1
                color: Mn.bg
                opacity: Mn.eink ? 1 : 0.6
            }
            Text {
                id: label
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, toast.parent.width - 2 * Mn.s4 - 2 * Mn.s4 - Mn.s3 - Mn.s2)
                text: toast.shown
                elide: Text.ElideMiddle
                color: Mn.bg
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsSm
                font.weight: Mn.weightMedium
            }
        }
    }
}
