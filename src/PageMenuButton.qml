import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

BarButton {
    id: button
    required property var editor
    tip: menu.opened ? "" : qsTr("Insert or delete pages (Ctrl+Shift+N)")
    active: menu.opened
    onClicked: menu.toggle()

    PopupLoader {
        id: menu
        sourceComponent: MnPopup {
            id: popup
            parent: button
            property bool deletable: false
            y: button.height + Mn.s3
            x: Math.round((button.width - width) / 2)
            onAboutToShow: deletable = backend.store.canDeletePage(button.editor.currentPage)

            contentItem: ColumnLayout {
                spacing: Mn.s2

                Text {
                    Layout.leftMargin: Mn.s1
                    text: qsTr("Insert after page %1").arg(button.editor.currentPage + 1)
                    color: Mn.muted
                    font.family: Mn.fontSans
                    font.pixelSize: Mn.fsXs
                    font.weight: Mn.weightMedium
                }

                Row {
                    spacing: Mn.s2
                    Repeater {
                        model: [qsTr("Blank"), qsTr("Lined"), qsTr("Grid"), qsTr("Dotted")]
                        TemplateTile {
                            required property string modelData
                            required property int index
                            title: modelData
                            template: index
                            active: button.editor.insertTemplate === index
                            onClicked: {
                                button.editor.addPage(index)
                                popup.close()
                            }
                        }
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: Mn.s1
                    implicitHeight: Mn.border
                    color: Mn.line
                }

                MenuRow {
                    Layout.fillWidth: true
                    text: qsTr("Delete this page")
                    hint: popup.deletable ? "" : backend.store.pageCount < 2 ? qsTr("Only page") : qsTr("PDF pages stay")
                    iconPath: Icons.trash
                    danger: true
                    enabled: popup.deletable
                    onClicked: {
                        button.editor.deletePage()
                        popup.close()
                    }
                }
            }
        }
    }

    component TemplateTile: AbstractButton {
        id: tile
        property string title: ""
        property int template: 0
        property bool active: false
        implicitWidth: 76
        implicitHeight: 104
        focusPolicy: Qt.NoFocus
        hoverEnabled: Mn.hovers

        background: Rectangle {
            radius: Mn.r
            color: tile.active ? Mn.accentSoft : tile.hovered ? Mn.hover : "transparent"
            border.width: tile.active ? Mn.borderStrong : Mn.border
            border.color: tile.active ? Mn.accent : tile.hovered ? Mn.lineStrong : Mn.line
            Behavior on color { ColorAnimation { duration: Mn.fast } }
        }
        contentItem: Item {
            Rectangle {
                id: sheet
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.topMargin: Mn.s2
                width: 44
                height: 58
                radius: 3
                color: Mn.dark ? Mn.surface2 : Mn.bg
                border.width: Mn.border
                border.color: Mn.lineStrong
                clip: true
                Repeater {
                    model: tile.template === 1 ? 5 : 0
                    Rectangle {
                        required property int index
                        x: 5
                        y: 10 + index * 9
                        width: sheet.width - 10
                        height: 1
                        color: Mn.lineStrong
                        opacity: Mn.eink ? 1 : 0.7
                    }
                }
                Repeater {
                    model: tile.template === 2 ? 7 : 0
                    Rectangle {
                        required property int index
                        x: 0
                        y: 3 + index * 8
                        width: sheet.width
                        height: 1
                        color: Mn.lineStrong
                        opacity: Mn.eink ? 1 : 0.5
                    }
                }
                Repeater {
                    model: tile.template === 2 ? 6 : 0
                    Rectangle {
                        required property int index
                        x: 2 + index * 8
                        y: 0
                        width: 1
                        height: sheet.height
                        color: Mn.lineStrong
                        opacity: Mn.eink ? 1 : 0.5
                    }
                }
                Repeater {
                    model: tile.template === 3 ? 5 * 7 : 0
                    Rectangle {
                        required property int index
                        x: 5 + (index % 5) * 8
                        y: 5 + Math.floor(index / 5) * 8
                        width: 2
                        height: 2
                        radius: 1
                        color: Mn.lineStrong
                    }
                }
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Mn.s2
                text: tile.title
                color: tile.active ? Mn.activeInk : Mn.ink
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsSm
                font.weight: Mn.weightMedium
            }
        }
    }
}
