import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Rectangle {
    id: strip
    readonly property real room: width - addButton.width
    readonly property real tabWidth: Math.max(140, Math.min(240, room / Math.max(1, tabs.count)))
    implicitHeight: Mn.controlH + Mn.border
    color: Mn.surface2
    clip: true

    function showMenu(tab) {
        menu.parent = tab
        menu.open()
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: Mn.border
        color: Mn.line
    }

    ListView {
        id: list
        width: Math.min(strip.room, tabs.count * strip.tabWidth)
        height: Mn.controlH
        orientation: ListView.Horizontal
        boundsBehavior: Flickable.StopAtBounds
        interactive: tabs.count * strip.tabWidth > strip.room
        clip: true
        model: tabs
        delegate: TouchTab {}
        Component.onCompleted: positionViewAtIndex(tabs.currentIndex, ListView.Contain)
        onWidthChanged: positionViewAtIndex(tabs.currentIndex, ListView.Contain)
        Binding on maximumFlickVelocity { when: Mn.eink; value: 1 }
    }

    Connections {
        target: tabs
        function onCurrentChanged() { list.positionViewAtIndex(tabs.currentIndex, ListView.Contain) }
    }

    BarButton {
        id: addButton
        x: list.width
        width: Mn.controlH
        height: Mn.controlH
        iconPath: Icons.plus
        tip: qsTr("New tab")
        onClicked: tabs.newTab()
    }

    PopupLoader {
        id: menu
        sourceComponent: MnPopup {
            id: popup
            parent: menu.parent
            y: Mn.controlH + Mn.s1

            function run(action) {
                popup.close()
                action()
            }

            contentItem: ColumnLayout {
                spacing: 0
                MenuRow {
                    Layout.fillWidth: true
                    text: qsTr("Move left")
                    iconPath: Icons.moveLeft
                    enabled: tabs.currentIndex > 0
                    onClicked: popup.run(() => tabs.moveTab(tabs.currentIndex, tabs.currentIndex - 1))
                }
                MenuRow {
                    Layout.fillWidth: true
                    text: qsTr("Move right")
                    iconPath: Icons.moveRight
                    enabled: tabs.currentIndex + 1 < tabs.count
                    onClicked: popup.run(() => tabs.moveTab(tabs.currentIndex, tabs.currentIndex + 1))
                }
                MenuRow {
                    Layout.fillWidth: true
                    text: qsTr("Close tab")
                    iconPath: Icons.close
                    onClicked: popup.run(() => tabs.closeCurrent())
                }
            }
        }
    }

    component TouchTab: AbstractButton {
        id: tab
        required property int index
        required property string title
        readonly property bool active: index === tabs.currentIndex
        readonly property color tint: active ? (Mn.eink ? Mn.bg : Mn.ink) : Mn.muted
        width: strip.tabWidth
        height: Mn.controlH
        focusPolicy: Qt.NoFocus
        Accessible.name: title
        onClicked: active ? strip.showMenu(tab) : tabs.activate(index)
        onPressAndHold: {
            tabs.activate(index)
            strip.showMenu(tab)
        }

        background: Rectangle {
            color: tab.active ? (Mn.eink ? Mn.ink : Mn.bg) : "transparent"
            Rectangle {
                anchors.right: parent.right
                width: Mn.border
                height: parent.height
                color: Mn.line
            }
        }
        contentItem: Item {
            Text {
                anchors.left: parent.left
                anchors.right: closeButton.left
                anchors.leftMargin: Mn.s3
                anchors.verticalCenter: parent.verticalCenter
                text: tab.title
                elide: Text.ElideRight
                color: tab.tint
                font.family: Mn.fontSans
                font.pixelSize: Mn.fsSm
                font.weight: Mn.weightMedium
            }
            AbstractButton {
                id: closeButton
                anchors.right: parent.right
                width: Mn.controlH
                height: Mn.controlH
                focusPolicy: Qt.NoFocus
                Accessible.name: qsTr("Close tab")
                onClicked: tabs.closeTab(tab.index)
                contentItem: Item {
                    IconGlyph {
                        anchors.centerIn: parent
                        width: 16
                        height: 16
                        path: Icons.close
                        color: tab.tint
                    }
                }
            }
        }
    }
}
