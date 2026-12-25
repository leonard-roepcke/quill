import QtQuick
import QtQuick.Controls.Basic

ScrollBar {
    id: bar
    policy: ScrollBar.AsNeeded

    Component {
        id: solid
        Rectangle {
            implicitWidth: 6
            implicitHeight: 6
            radius: 3
            color: Mn.ink
            visible: bar.size < 1
        }
    }

    Component.onCompleted: if (Mn.eink) contentItem = solid.createObject(bar)
}
