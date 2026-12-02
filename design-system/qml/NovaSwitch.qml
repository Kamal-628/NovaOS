import QtQuick
import Nova.DesignSystem

Item {
    id: root

    property bool checked: false
    property bool enabledState: true

    signal toggled(bool checked)

    implicitWidth: NovaTheme.scaled(44)
    implicitHeight: NovaTheme.scaled(24)
    opacity: enabledState ? 1.0 : 0.45

    Accessible.role: Accessible.CheckBox
    Accessible.checked: root.checked

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: root.checked ? NovaTheme.accentColor : NovaTheme.glassFill
        border.width: 1
        border.color: root.checked ? NovaTheme.accentColor : NovaTheme.glassBorder

        Behavior on color {
            enabled: !NovaTheme.reducedMotion
            ColorAnimation { duration: NovaTheme.animationFast }
        }

        Rectangle {
            width: parent.height - 6
            height: width
            radius: width / 2
            anchors.verticalCenter: parent.verticalCenter
            x: root.checked ? parent.width - width - 3 : 3
            color: "#FFFFFF"
            border.width: 0.5
            border.color: "#22000000"

            Behavior on x {
                enabled: !NovaTheme.reducedMotion
                NumberAnimation { duration: NovaTheme.animationFast; easing.type: Easing.OutCubic }
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        enabled: root.enabledState
        cursorShape: Qt.PointingHandCursor
        onClicked: {
            root.checked = !root.checked
            root.toggled(root.checked)
        }
    }

    Keys.onSpacePressed: {
        if (enabledState) {
            checked = !checked
            toggled(checked)
        }
    }
}
