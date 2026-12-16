import QtQuick
import QtQuick.Controls.Basic

Rectangle {
    id: strip
    readonly property real tabWidth: Math.max(96, Math.min(220, (width - 2 * Mn.s2 - addButton.width) / Math.max(1, tabs.count)))
    readonly property string closePath: "M7 7 L17 17 M17 7 L7 17"
    readonly property string plusPath: "M12 5 V19 M5 12 H19"

    implicitHeight: 36
    color: Mn.surface2
    clip: true

    Shortcut { sequences: ["Ctrl+N", "Ctrl+T"]; context: Qt.ApplicationShortcut; onActivated: tabs.newTab() }
    Shortcut { sequences: ["Ctrl+W", "Ctrl+F4"]; context: Qt.ApplicationShortcut; onActivated: tabs.closeCurrent() }
    Shortcut { sequences: ["Ctrl+Tab", "Ctrl+PgDown"]; context: Qt.ApplicationShortcut; onActivated: tabs.next() }
    Shortcut { sequences: ["Ctrl+Shift+Tab", "Ctrl+PgUp"]; context: Qt.ApplicationShortcut; onActivated: tabs.previous() }
    Shortcut { sequence: "Ctrl+1"; context: Qt.ApplicationShortcut; onActivated: tabs.activate(0) }
    Shortcut { sequence: "Ctrl+2"; context: Qt.ApplicationShortcut; onActivated: tabs.activate(1) }
    Shortcut { sequence: "Ctrl+3"; context: Qt.ApplicationShortcut; onActivated: tabs.activate(2) }
    Shortcut { sequence: "Ctrl+4"; context: Qt.ApplicationShortcut; onActivated: tabs.activate(3) }
    Shortcut { sequence: "Ctrl+5"; context: Qt.ApplicationShortcut; onActivated: tabs.activate(4) }
    Shortcut { sequence: "Ctrl+6"; context: Qt.ApplicationShortcut; onActivated: tabs.activate(5) }
    Shortcut { sequence: "Ctrl+7"; context: Qt.ApplicationShortcut; onActivated: tabs.activate(6) }
    Shortcut { sequence: "Ctrl+8"; context: Qt.ApplicationShortcut; onActivated: tabs.activate(7) }
    Shortcut { sequence: "Ctrl+9"; context: Qt.ApplicationShortcut; onActivated: tabs.activate(tabs.count - 1) }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: Mn.border
        color: Mn.line
    }

    Item {
        id: row
        x: Mn.s2
        width: tabs.count * strip.tabWidth
        height: parent.height

        Repeater {
            model: tabs
            TabItem {}
        }
    }

    Item {
        id: addButton
        x: row.x + row.width + Mn.s1
        width: 28
        height: 28
        anchors.verticalCenter: parent.verticalCenter

        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: addArea.containsMouse ? Mn.hover : "transparent"
        }
        IconGlyph {
            anchors.centerIn: parent
            width: 16
            height: 16
            path: strip.plusPath
            color: addArea.containsMouse ? Mn.ink : Mn.muted
        }
        MouseArea {
            id: addArea
            anchors.fill: parent
            hoverEnabled: true
            onClicked: tabs.newTab()
        }
        MnTooltip {
            visible: addArea.containsMouse
            text: qsTr("New tab (Ctrl+T)")
        }
    }

    component TabItem: Item {
        id: tab
        required property int index
        required property string title
        readonly property bool active: index === tabs.currentIndex
        readonly property bool hovered: tabArea.containsMouse || closeArea.containsMouse
        property real offset: 0
        property bool dragging: false

        x: index * strip.tabWidth + offset
        width: strip.tabWidth
        height: strip.height
        z: dragging ? 2 : active ? 1 : 0
        Behavior on x { enabled: !tab.dragging; NumberAnimation { duration: Mn.fast; easing.type: Easing.OutCubic } }

        Rectangle {
            anchors.fill: parent
            anchors.topMargin: Mn.s1 + 2
            anchors.bottomMargin: -radius
            radius: Mn.rSm
            color: tab.active ? Mn.bg : tab.hovered ? Mn.hover : "transparent"
            border.width: tab.active ? Mn.border : 0
            border.color: Mn.line
            Behavior on color { ColorAnimation { duration: Mn.fast } }
        }

        Rectangle {
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: 2
            width: Mn.border
            height: 16
            color: Mn.line
            visible: !tab.active && tab.index + 1 !== tabs.currentIndex && tab.index + 1 < tabs.count
        }

        MouseArea {
            id: tabArea
            property real pressX: 0
            anchors.fill: parent
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.MiddleButton
            onPressed: mouse => {
                pressX = mapToItem(strip, mouse.x, 0).x
                if (mouse.button === Qt.LeftButton)
                    tabs.activate(tab.index)
            }
            onPositionChanged: mouse => {
                if (!(pressedButtons & Qt.LeftButton))
                    return
                const delta = mapToItem(strip, mouse.x, 0).x - pressX
                tab.dragging = tab.dragging || Math.abs(delta) > 6
                if (tab.dragging)
                    tab.offset = delta
            }
            onReleased: mouse => {
                if (mouse.button === Qt.MiddleButton) {
                    tabs.closeTab(tab.index)
                    return
                }
                if (!tab.dragging)
                    return
                const target = Math.max(0, Math.min(tabs.count - 1, Math.round(tab.x / strip.tabWidth)))
                tab.dragging = false
                tab.offset = 0
                tabs.moveTab(tab.index, target)
            }
            onCanceled: {
                tab.dragging = false
                tab.offset = 0
            }
        }

        Text {
            anchors.left: parent.left
            anchors.right: closeButton.left
            anchors.leftMargin: Mn.s3
            anchors.rightMargin: Mn.s1
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: 2
            text: tab.title
            elide: Text.ElideMiddle
            color: tab.active ? Mn.ink : Mn.muted
            font.family: Mn.fontSans
            font.pixelSize: Mn.fsSm
            font.weight: tab.active ? Mn.weightMedium : Mn.weightRegular
        }

        Item {
            id: closeButton
            anchors.right: parent.right
            anchors.rightMargin: Mn.s2
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: 2
            width: 20
            height: 20
            opacity: tab.active || tab.hovered ? 1 : 0

            Rectangle {
                anchors.fill: parent
                radius: height / 2
                color: closeArea.containsMouse ? Mn.hover : "transparent"
            }
            IconGlyph {
                anchors.centerIn: parent
                width: 12
                height: 12
                path: strip.closePath
                color: closeArea.containsMouse ? Mn.ink : Mn.muted
            }
            MouseArea {
                id: closeArea
                anchors.fill: parent
                hoverEnabled: true
                onClicked: tabs.closeTab(tab.index)
            }
        }
    }
}
