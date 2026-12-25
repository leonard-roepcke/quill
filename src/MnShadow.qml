import QtQuick
import QtQuick.Effects

Item {
    id: shadow
    property real radius: Mn.r
    property bool small: false

    Loader {
        anchors.fill: parent
        active: !Mn.eink
        sourceComponent: Item {
            RectangularShadow {
                anchors.fill: parent
                visible: !shadow.small
                radius: shadow.radius
                offset: Qt.vector2d(0, Mn.dark ? 16 : 14)
                blur: Mn.dark ? 40 : 36
                color: Mn.shadowFar
            }
            RectangularShadow {
                anchors.fill: parent
                visible: !shadow.small
                radius: shadow.radius
                offset: Qt.vector2d(0, 2)
                blur: 6
                color: Mn.shadowNear
            }
            RectangularShadow {
                anchors.fill: parent
                visible: shadow.small
                radius: shadow.radius
                offset: Qt.vector2d(0, 1)
                blur: 3
                color: Mn.shadowSm
            }
        }
    }
}
