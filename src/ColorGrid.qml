import QtQuick
import QtQuick.Controls.Basic

Grid {
    id: grid
    property color current: "black"
    signal picked(string value)
    columns: 3
    spacing: Mn.s1

    Repeater {
        model: 3 * ColorNames.gridHues.length
        ColorCell { value: ColorNames.gridColor(Math.floor(index / 3), index % 3) }
    }
    Repeater {
        model: ["#ffffff", "#8c8c8c", "#000000"]
        ColorCell {
            required property string modelData
            value: modelData
        }
    }

    component ColorCell: AbstractButton {
        id: cell
        required property int index
        property string value: ""
        readonly property bool active: Qt.colorEqual(value, grid.current)
        readonly property string name: ColorNames.describe(value)
        width: (grid.width - 2 * grid.spacing) / 3
        height: Mn.controlH
        focusPolicy: Qt.NoFocus
        Accessible.name: name
        onClicked: grid.picked(value)

        background: Rectangle {
            radius: Mn.rXs
            color: cell.active ? Mn.ink : Mn.surface
            border.width: Mn.border
            border.color: Mn.ink
        }
        contentItem: Item {
            Rectangle {
                id: chip
                anchors.left: parent.left
                anchors.leftMargin: Mn.s2
                anchors.verticalCenter: parent.verticalCenter
                width: 28
                height: 28
                radius: 14
                color: cell.value
                border.width: 2
                border.color: cell.active ? Mn.bg : Mn.ink
            }
            Text {
                anchors.left: chip.right
                anchors.right: parent.right
                anchors.leftMargin: Mn.s2
                anchors.rightMargin: Mn.s1
                anchors.verticalCenter: parent.verticalCenter
                text: cell.name
                color: cell.active ? Mn.bg : Mn.ink
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 9
                elide: Text.ElideRight
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsXs
                font.weight: Mn.weightMedium
            }
        }
    }
}
