import QtQuick
import QtQuick.Controls.Basic

Popup {
    id: popup
    padding: Mn.s3
    margins: Mn.s2

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Mn.fast }
    }
    exit: Transition {
        NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Mn.fast }
    }

    background: Item {
        MnShadow {
            anchors.fill: parent
            radius: Mn.rLg
        }
        Rectangle {
            anchors.fill: parent
            radius: Mn.rLg
            color: Mn.surface
            border.width: Mn.border
            border.color: Mn.line
        }
    }
}
