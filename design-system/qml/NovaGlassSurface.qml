import QtQuick
import Nova.DesignSystem

Rectangle {
    id: root

    property bool elevated: false
    property real cornerRadius: NovaTheme.cornerRadiusMedium
    property bool specularEdge: true

    radius: cornerRadius
    color: elevated ? NovaTheme.glassElevatedFill : NovaTheme.glassFill
    border.width: 1
    border.color: NovaTheme.glassBorder
    clip: true

    Behavior on color {
        ColorAnimation { duration: 180; easing.type: Easing.OutCubic }
    }
    Behavior on border.color {
        ColorAnimation { duration: 180; easing.type: Easing.OutCubic }
    }

    Rectangle {
        id: topSpecular
        visible: root.specularEdge
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        height: Math.max(1, Math.min(parent.height * 0.45, 48))
        radius: root.radius
        gradient: Gradient {
            GradientStop { position: 0.0; color: NovaTheme.glassHighlight }
            GradientStop { position: 1.0; color: "transparent" }
        }
    }
}
