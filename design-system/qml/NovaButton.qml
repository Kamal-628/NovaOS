import QtQuick
import Nova.DesignSystem

Rectangle {
    id: root

    property string text: ""
    property bool primary: false
    property bool enabledState: true
    property alias hovered: hoverArea.containsMouse

    signal clicked()

    implicitWidth: Math.max(88, labelItem.implicitWidth + 28)
    implicitHeight: 34
    radius: NovaTheme.cornerRadiusSmall
    opacity: enabledState ? 1.0 : 0.48
    scale: hoverArea.pressed && enabledState ? 0.96 : 1.0

    color: {
        if (primary) {
            return hoverArea.containsMouse ? Qt.lighter(NovaTheme.accentColor, 1.12) : NovaTheme.accentColor
        }
        return hoverArea.containsMouse ? NovaTheme.glassElevatedFill : NovaTheme.glassFill
    }

    border.width: primary ? 0 : 1
    border.color: NovaTheme.glassBorder

    Accessible.role: Accessible.Button
    Accessible.name: root.text

    Behavior on scale {
        NumberAnimation { duration: 110; easing.type: Easing.OutQuad }
    }
    Behavior on color {
        ColorAnimation { duration: 140 }
    }

    Text {
        id: labelItem
        anchors.centerIn: parent
        text: root.text
        font.pixelSize: 13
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
