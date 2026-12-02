import QtQuick
import Nova.DesignSystem

Rectangle {
    id: root

    property string text: ""
    property bool primary: false
    property bool enabledState: true
    property alias hovered: hoverArea.containsMouse

    signal clicked()

    implicitWidth: Math.max(NovaTheme.scaled(88), labelItem.implicitWidth + NovaTheme.scaled(28))
    implicitHeight: NovaTheme.scaled(32)
    radius: NovaTheme.cornerRadiusSmall
    opacity: enabledState ? 1.0 : 0.48
    scale: hoverArea.pressed && enabledState && !NovaTheme.reducedMotion ? 0.965 : 1.0

    color: {
        if (primary) {
            return hoverArea.containsMouse ? Qt.lighter(NovaTheme.accentColor, 1.12) : NovaTheme.accentColor
        }
        return hoverArea.containsMouse ? NovaTheme.glassElevatedFill : NovaTheme.glassFill
    }

    border.width: primary ? 0 : 1
    border.color: hoverArea.activeFocus ? NovaTheme.accentColor : NovaTheme.glassBorder

    Accessible.role: Accessible.Button
    Accessible.name: root.text

    Behavior on scale {
        enabled: !NovaTheme.reducedMotion
        NumberAnimation { duration: NovaTheme.animationFast; easing.type: Easing.OutQuad }
    }
    Behavior on color {
        enabled: !NovaTheme.reducedMotion
        ColorAnimation { duration: NovaTheme.animationFast }
    }

    Text {
        id: labelItem
        anchors.centerIn: parent
        text: root.text
        font.family: NovaTheme.fontFamilySans
        font.pixelSize: NovaTheme.scaled(13)
        font.weight: root.primary ? Font.DemiBold : Font.Medium
        color: root.primary ? "#FFFFFF" : NovaTheme.textPrimary
    }

    MouseArea {
        id: hoverArea
        anchors.fill: parent
        hoverEnabled: true
        enabled: root.enabledState
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
