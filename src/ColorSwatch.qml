import QtQuick
import QtQuick.Controls.Basic

AbstractButton {
    id: control
    property color swatch: "black"
    property bool active: false
    property int size: 28
    property string mark: ""
    property string caption: ""
    readonly property bool captioned: Mn.eink && caption.length > 0
    readonly property real lift: captioned ? -Mn.s2 : 0
    readonly property color markInk: 0.299 * swatch.r + 0.587 * swatch.g + 0.114 * swatch.b > 0.5 ? "black" : "white"
    implicitWidth: captioned ? 60 : Mn.touch ? Math.max(size, Mn.controlHSm) : size
    implicitHeight: captioned ? size + Mn.s4 : Mn.controlHSm
    focusPolicy: Qt.NoFocus
    hoverEnabled: Mn.hovers

    contentItem: Item {
        Rectangle {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: control.lift
            width: control.size
            height: control.size
            radius: width / 2
            color: "transparent"
            border.width: Mn.focusWidth
            border.color: control.active ? Mn.accent : control.hovered ? Mn.lineStrong : "transparent"
            Behavior on border.color { ColorAnimation { duration: Mn.fast } }
        }
        Rectangle {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: control.lift
            width: control.size - 8
            height: control.size - 8
            radius: width / 2
            color: control.swatch
            border.width: Mn.border
            border.color: Mn.swatchLine
        }
        Loader {
            anchors.bottom: parent.bottom
            width: parent.width
            active: control.captioned
            sourceComponent: Rectangle {
                height: label.height
                radius: Mn.s1
                color: control.active ? Mn.ink : "transparent"
                Text {
                    id: label
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: control.caption
                    color: control.active ? Mn.bg : Mn.ink
                    fontSizeMode: Text.HorizontalFit
                    minimumPixelSize: 9
                    font.family: Mn.fontSans
                    font.pixelSize: 12
                    font.weight: Mn.weightMedium
                }
            }
        }
        Loader {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: control.lift
            active: Mn.eink && control.mark.length > 0
            sourceComponent: Text {
                text: control.mark
                color: control.markInk
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsSm
                font.weight: Mn.weightSemibold
            }
        }
    }
    background: Item {}
}
