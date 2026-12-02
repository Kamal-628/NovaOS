import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem

NovaGlassSurface {
    id: root

    required property var dockModel

    signal itemTriggered(string appId)

    elevated: true
    cornerRadius: 22
    implicitWidth: dockRow.implicitWidth + 24
    implicitHeight: NovaTheme.dockHeight

    Row {
        id: dockRow
        anchors.centerIn: parent
        spacing: 10

        Repeater {
            model: root.dockModel

            delegate: Item {
                id: iconSlot
                required property string appId
                required property string title
                required property string iconGlyph
                required property string accentHex
                required property bool running

                width: 48
                height: 54

                Rectangle {
                    id: tooltip
                    visible: dockMa.containsMouse
                    anchors.bottom: tile.top
                    anchors.bottomMargin: 10
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: tipText.implicitWidth + 16
                    height: 24
                    radius: 7
                    color: NovaTheme.glassElevatedFill
                    border.width: 1
                    border.color: NovaTheme.glassBorder

                    Text {
                        id: tipText
                        anchors.centerIn: parent
                        text: iconSlot.title
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        color: NovaTheme.textPrimary
                    }
                }

                Rectangle {
                    id: tile
                    width: 44
                    height: 44
                    radius: 12
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: dockMa.containsMouse ? 10 : 6
                    scale: dockMa.pressed ? 0.92 : (dockMa.containsMouse ? 1.18 : 1.0)
                    color: iconSlot.accentHex
                    border.width: 1
                    border.color: "#33FFFFFF"

                    Behavior on scale {
                        NumberAnimation { duration: 150; easing.type: Easing.OutBack }
                    }
                    Behavior on anchors.bottomMargin {
                        NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                    }

                    Text {
                        anchors.centerIn: parent
                        text: iconSlot.iconGlyph
                        font.pixelSize: 16
                        font.weight: Font.Bold
                        color: "#FFFFFF"
                    }
                }

                Rectangle {
                    visible: iconSlot.running
                    width: 5
                    height: 5
                    radius: 2.5
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 0
                    color: NovaTheme.textPrimary
                    opacity: 0.85
                }

                MouseArea {
                    id: dockMa
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        root.dockModel.activateItem(iconSlot.appId)
                        root.itemTriggered(iconSlot.appId)
                    }
                }
            }
        }
    }
}
