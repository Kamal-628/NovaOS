import QtQuick
import Nova.DesignSystem

Item {
    id: root

    property real from: 0.0
    property real to: 1.0
    property real value: 0.5
    property bool enabledState: true

    signal valueEdited(real newValue)

    implicitWidth: 200
    implicitHeight: NovaTheme.scaled(26)
    opacity: enabledState ? 1.0 : 0.45

    readonly property real normalized: {
        const span = to - from
        if (span <= 0) return 0
        return Math.max(0, Math.min(1, (value - from) / span))
    }

    Accessible.role: Accessible.Slider

    Rectangle {
        id: track
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.right: parent.right
        height: 5
        radius: 2.5
        color: NovaTheme.glassBorder

        Rectangle {
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: Math.max(0, parent.width * root.normalized)
            radius: parent.radius
            color: NovaTheme.accentColor
        }
    }

    Rectangle {
        id: handle
        width: NovaTheme.scaled(16)
        height: width
        radius: width / 2
        anchors.verticalCenter: parent.verticalCenter
        x: Math.max(0, Math.min(parent.width - width, (parent.width - width) * root.normalized))
        color: "#FFFFFF"
        border.width: dragMa.containsMouse || dragMa.pressed ? 2 : 1
        border.color: dragMa.containsMouse || dragMa.pressed ? NovaTheme.accentColor : "#330F172A"
        scale: dragMa.pressed && !NovaTheme.reducedMotion ? 1.12 : 1.0

        Behavior on scale {
            enabled: !NovaTheme.reducedMotion
            NumberAnimation { duration: NovaTheme.animationFast }
        }
    }

    MouseArea {
        id: dragMa
        anchors.fill: parent
        hoverEnabled: true
        enabled: root.enabledState
        cursorShape: Qt.PointingHandCursor

        function updateFromX(mx) {
            const ratio = Math.max(0, Math.min(1, mx / Math.max(1, width)))
            const v = root.from + ratio * (root.to - root.from)
            root.value = v
            root.valueEdited(v)
        }

        onPressed: function(mouse) { updateFromX(mouse.x) }
        onPositionChanged: function(mouse) {
            if (pressed) updateFromX(mouse.x)
        }
    }
}
