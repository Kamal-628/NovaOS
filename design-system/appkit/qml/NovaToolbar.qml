import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem

Rectangle {
    id: root

    default property alias items: toolbarRow.data

    Layout.fillWidth: true
    implicitHeight: NovaTheme.scaled(46)
    color: NovaTheme.glassFill

    RowLayout {
        id: toolbarRow
        anchors.fill: parent
        anchors.leftMargin: NovaTheme.spacingM
        anchors.rightMargin: NovaTheme.spacingM
        spacing: NovaTheme.spacingS
    }

    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: 1
        color: NovaTheme.glassBorder
    }
}
