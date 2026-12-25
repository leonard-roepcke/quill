import QtQuick
import QtQuick.Controls.Basic

Popup {
    id: popup
    padding: Mn.s3
    margins: Mn.s2

    enter: Mn.eink ? null : fadeIn
    exit: Mn.eink ? null : fadeOut
    modal: Mn.touch
    closePolicy: Popup.CloseOnEscape | (Mn.touch ? Popup.CloseOnPressOutside : Popup.CloseOnPressOutsideParent)
    onVisibleChanged: visible ? Mn.track(popup) : Mn.untrack(popup)
    Component.onDestruction: Mn.untrack(popup)

    Overlay.modal: Rectangle { color: "transparent" }

    readonly property Transition fadeIn: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Mn.fast }
    }
    readonly property Transition fadeOut: Transition {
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
            border.width: Mn.borderPopup
            border.color: Mn.line
        }
    }
}
