import QtQuick
import Nova.DesignSystem

Rectangle {
    id: root

    property string text: ""
    property bool emphasized: false
    property bool active: false

    signal triggered()

    implicitWidth: menuLabel.implicitWidth + 18
    implicitHeight: NovaTheme.menuBarHeight - 6
    radius: 6
    color: (active || mouseArea.containsMouse) ? NovaTheme.glassHighlight : "transparent"

    Accessible.role: Accessible.MenuItem
    Accessible.name: root.text

    Behavior on color {
        ColorAnimation { duration: 100 }
    }

    Text {
        id: menuLabel
        anchors.centerIn: parent
        text: root.text
        font.pixelSize: 13
        font.weight: root.emphasized ? Font.Bold : Font.Medium
        color: NovaTheme.textPrimary
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.triggered()
    }
}
