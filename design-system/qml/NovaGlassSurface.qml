import QtQuick
import QtQuick.Effects
import Nova.DesignSystem

Item {
    id: root

    property bool elevated: false
    property bool dropShadow: false
    property real cornerRadius: NovaTheme.cornerRadiusMedium
    property bool specularEdge: true
    property alias border: glassRect.border
    property alias color: glassRect.color
    property alias radius: glassRect.radius

    default property alias contentData: contentItem.data

    Rectangle {
        id: shadowSource
        anchors.fill: glassRect
        radius: glassRect.radius
        color: "#000000"
        visible: false
    }

    Loader {
        active: root.dropShadow && !NovaTheme.reducedMotion
        anchors.fill: shadowSource
        z: -1
        sourceComponent: MultiEffect {
            source: shadowSource
            shadowEnabled: true
            shadowBlur: 0.72
            shadowOpacity: NovaTheme.shadowOpacity
            shadowVerticalOffset: 8
            shadowHorizontalOffset: 0
            shadowColor: "#000000"
        }
    }

    Rectangle {
        id: glassRect
        anchors.fill: parent
        radius: root.cornerRadius
        color: root.elevated ? NovaTheme.glassElevatedFill : NovaTheme.glassFill
        border.width: 1
        border.color: NovaTheme.glassBorder
        clip: true

        Behavior on color {
            enabled: !NovaTheme.reducedMotion
            ColorAnimation { duration: NovaTheme.animationNormal; easing.type: Easing.OutCubic }
        }
        Behavior on border.color {
            enabled: !NovaTheme.reducedMotion
            ColorAnimation { duration: NovaTheme.animationNormal; easing.type: Easing.OutCubic }
        }

        Rectangle {
            id: topSpecular
            visible: root.specularEdge
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 1
            height: Math.max(1, Math.min(parent.height * 0.38, 42))
            radius: Math.max(0, glassRect.radius - 1)
            gradient: Gradient {
                GradientStop { position: 0.0; color: NovaTheme.glassHighlight }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }

        Item {
            id: contentItem
            anchors.fill: parent
        }
    }
}
