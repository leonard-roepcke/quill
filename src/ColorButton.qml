import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ColorSwatch {
    id: button
    required property var editor
    readonly property int target: 44
    swatch: editor.color
    active: menu.opened
    onClicked: menu.opened ? menu.close() : menu.open()

    MnTooltip {
        visible: button.hovered && !menu.opened
        text: qsTr("Color (1–5)")
    }

    MnPopup {
        id: menu
        property bool picking: false
        y: button.height + Mn.s3
        x: Math.round((button.width - width) / 2)
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutsideParent
        onClosed: picking = false
        onOpened: picker.load(button.editor.color)

        contentItem: ColumnLayout {
            spacing: Mn.s2

            MenuLabel { text: qsTr("Presets") }
            Row {
                spacing: Mn.s1
                Repeater {
                    model: button.editor.swatches
                    ColorSwatch {
                        required property var modelData
                        required property int index
                        size: button.target
                        swatch: modelData
                        active: button.editor.colorIndex === index
                        onClicked: {
                            button.editor.selectColor(index)
                            menu.close()
                        }
                    }
                }
            }

            MenuLabel {
                Layout.topMargin: Mn.s1
                text: qsTr("Recent colors")
            }
            Row {
                spacing: Mn.s1
                Repeater {
                    model: colorMemory.recentColors
                    ColorSwatch {
                        required property string modelData
                        size: button.target
                        swatch: modelData
                        active: button.editor.colorIndex < 0 && Qt.colorEqual(button.editor.color, modelData)
                        onClicked: {
                            button.editor.useCustomColor(modelData)
                            menu.close()
                        }
                    }
                }
                AbstractButton {
                    id: plus
                    width: button.target
                    height: button.target
                    focusPolicy: Qt.NoFocus
                    hoverEnabled: true
                    onClicked: menu.picking = !menu.picking
                    background: Rectangle {
                        anchors.fill: parent
                        anchors.margins: 4
                        radius: width / 2
                        color: menu.picking ? Mn.accentSoft : plus.hovered ? Mn.hover : "transparent"
                        border.width: Mn.borderStrong
                        border.color: menu.picking ? Mn.accent : Mn.lineStrong
                    }
                    contentItem: Item {
                        IconGlyph {
                            anchors.centerIn: parent
                            width: 18
                            height: 18
                            path: "M12 5 V19 M5 12 H19"
                            color: menu.picking ? Mn.accent : Mn.ink
                        }
                    }
                    MnTooltip {
                        visible: plus.hovered
                        text: qsTr("Custom color")
                    }
                }
            }

            ColorPicker {
                id: picker
                Layout.topMargin: Mn.s2
                visible: menu.picking
                onPicked: value => {
                    button.editor.useCustomColor(value)
                    menu.close()
                }
            }
        }
    }

    component MenuLabel: Text {
        color: Mn.muted
        font.family: Mn.fontSans
        font.pixelSize: Mn.fsXs
        font.weight: Mn.weightMedium
    }

}
