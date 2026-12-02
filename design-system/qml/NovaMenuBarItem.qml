import QtQuick
import QtQuick.Controls
import Nova.DesignSystem

Rectangle {
    id: root

    property string text: ""
    property bool emphasized: false
    property bool active: false
    property string iconSource: ""
    property string toolTipText: ""

    signal triggered()

    implicitWidth: itemRow.implicitWidth + NovaTheme.scaled(16)
    implicitHeight: NovaTheme.menuBarHeight - 6
    radius: 6
    color: (active || mouseArea.containsMouse || activeFocus) ? NovaTheme.glassHighlight : "transparent"
    border.width: activeFocus ? 1 : 0
    border.color: activeFocus ? NovaTheme.accentColor : "transparent"
    activeFocusOnTab: true

    Accessible.role: Accessible.MenuItem
    Accessible.name: root.text

    Keys.onReturnPressed: root.triggered()
    Keys.onEnterPressed: root.triggered()
    Keys.onSpacePressed: root.triggered()

    ToolTip.visible: mouseArea.containsMouse && root.toolTipText.length > 0
    ToolTip.delay: 450
    ToolTip.text: root.toolTipText

    Behavior on color {
        enabled: !NovaTheme.reducedMotion
        ColorAnimation { duration: NovaTheme.animationFast }
    }

    Row {
        id: itemRow
        anchors.centerIn: parent
        spacing: 5

        Image {
            visible: root.iconSource.length > 0
            width: NovaTheme.scaled(14)
            height: NovaTheme.scaled(14)
            anchors.verticalCenter: parent.verticalCenter
            source: root.iconSource
            sourceSize.width: 24
            sourceSize.height: 24
            smooth: true
            mipmap: true
        }

        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: root.text.length > 0
            text: root.text
            font.family: NovaTheme.fontFamilySans
            font.pixelSize: NovaTheme.scaled(12)
            font.weight: root.emphasized ? Font.DemiBold : Font.Medium
            color: NovaTheme.textPrimary
        }
    }

    MouseArea {
        id: mouseArea
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.triggered()
    }
}
