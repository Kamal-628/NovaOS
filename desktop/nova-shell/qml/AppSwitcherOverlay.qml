import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem

Item {
    id: root

    required property var windowModel
    property bool open: false

    signal closeRequested()

    anchors.fill: parent
    visible: open
    z: 75

    Keys.onEscapePressed: root.closeRequested()
    Keys.onReturnPressed: root.closeRequested()

    MouseArea {
        anchors.fill: parent
        onClicked: root.closeRequested()
    }

    NovaGlassSurface {
        anchors.centerIn: parent
        width: Math.min(parent.width - 120, Math.max(320, switcherRow.implicitWidth + 44))
        height: 146
        elevated: true
        dropShadow: true
        cornerRadius: NovaTheme.cornerRadiusLarge

        Row {
            id: switcherRow
            anchors.centerIn: parent
            spacing: 14

            Repeater {
                model: root.windowModel
                delegate: Rectangle {
                    id: itemTile
                    required property int windowId
                    required property string title
                    required property string appId
                    required property bool activated

                    width: 112
                    height: 108
                    radius: NovaTheme.cornerRadiusMedium
                    color: activated ? NovaTheme.accentColor : NovaTheme.glassFill
                    border.width: 1
                    border.color: activated ? "#FFFFFF" : NovaTheme.glassBorder

                    Column {
                        anchors.centerIn: parent
                        spacing: 8

                        Rectangle {
                            width: 44; height: 44; radius: 12
                            anchors.horizontalCenter: parent.horizontalCenter
                            color: activated ? "#33FFFFFF" : NovaTheme.glassElevatedFill

                            Text {
                                anchors.centerIn: parent
                                text: (itemTile.title.length > 0 ? itemTile.title : itemTile.appId).slice(0, 2).toUpperCase()
                                font.pixelSize: 15
                                font.weight: Font.Bold
                                color: "#FFFFFF"
                            }
                        }

                        Text {
                            width: 96
                            horizontalAlignment: Text.AlignHCenter
                            text: itemTile.title
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            color: activated ? "#FFFFFF" : NovaTheme.textPrimary
                            elide: Text.ElideRight
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.windowModel.activateWindow(itemTile.windowId)
                            root.closeRequested()
                        }
                    }
                }
            }
        }
    }
}
