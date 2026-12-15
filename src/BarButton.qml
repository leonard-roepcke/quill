import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

AbstractButton {
    id: control
    property string iconPath: ""
    property string tip: ""
    property bool active: false
    implicitWidth: 34
    implicitHeight: 34
    focusPolicy: Qt.NoFocus
    hoverEnabled: true
    opacity: enabled ? 1 : 0.35

    background: Rectangle {
        radius: Math.min(4, theme.radius)
        color: control.active ? theme.accent : control.hovered ? "#2e2e34" : "transparent"
    }
    contentItem: IconGlyph {
        width: 20
        height: 20
        path: control.iconPath
        color: control.active ? theme.accentForeground : "#e6e6e6"
    }

    ToolTip.visible: hovered && tip.length > 0
    ToolTip.delay: 600
    ToolTip.text: tip
}
