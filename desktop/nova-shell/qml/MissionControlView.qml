import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem

Item {
    id: root

    required property var windowModel
    property bool open: false

    signal closeRequested()
    signal workspaceSelected(int index)

    visible: opacity > 0.01
    opacity: open ? 1.0 : 0.0
    scale: open ? 1.0 : 1.03

    Behavior on opacity {
        enabled: !NovaTheme.reducedMotion
        NumberAnimation { duration: NovaTheme.animationNormal; easing.type: Easing.OutCubic }
    }
    Behavior on scale {
        enabled: !NovaTheme.reducedMotion
        NumberAnimation { duration: NovaTheme.animationNormal; easing.type: Easing.OutCubic }
    }

    Keys.onEscapePressed: root.closeRequested()

    Rectangle {
        anchors.fill: parent
        color: NovaTheme.darkMode ? "#CC070B16" : "#D6E2E8F0"

        MouseArea {
            anchors.fill: parent
            onClicked: root.closeRequested()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 28
        spacing: 22

        // Virtual Desktop Spaces Strip
        NovaGlassSurface {
            Layout.fillWidth: true
            Layout.preferredHeight: 92
            elevated: true
            dropShadow: true
            cornerRadius: NovaTheme.cornerRadiusLarge

            MouseArea {
                anchors.fill: parent
                onClicked: {}
            }

            RowLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 12

                Repeater {
                    model: root.windowModel.workspaceCount
                    delegate: Rectangle {
                        required property int index
                        property bool isCurrent: root.windowModel.currentWorkspace === index

                        Layout.preferredWidth: 144
                        Layout.fillHeight: true
                        radius: NovaTheme.cornerRadiusMedium
                        color: isCurrent ? NovaTheme.accentColor : NovaTheme.glassFill
                        border.width: isCurrent ? 2 : 1
                        border.color: isCurrent ? "#FFFFFF" : NovaTheme.glassBorder

                        Column {
                            anchors.centerIn: parent
                            spacing: 4

                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: "Space " + (index + 1)
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                color: isCurrent ? "#FFFFFF" : NovaTheme.textPrimary
                            }
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                readonly property int winCount: root.windowModel.windowCountInWorkspace(index)
                                text: winCount === 1 ? "1 window" : (winCount + " windows")
                                font.pixelSize: 10
                                color: isCurrent ? "#E2E8F0" : NovaTheme.textMuted
                            }
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.workspaceSelected(index)
                        }
                    }
                }

                NovaButton {
                    text: "+ Space"
                    onClicked: root.windowModel.addWorkspace()
                }

                Item { Layout.fillWidth: true }

                NovaButton {
                    text: "Done"
                    primary: true
                    onClicked: root.closeRequested()
                }
            }
        }

        // Open Windows Overview Grid
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            Text {
                anchors.centerIn: parent
                visible: root.windowModel.count === 0
                text: "No open Wayland windows in Mission Control.\nLaunch an application from the Dock or Launchpad."
                horizontalAlignment: Text.AlignHCenter
                font.pixelSize: 15
                color: NovaTheme.textSecondary
            }

            GridView {
                id: overviewGrid
                anchors.fill: parent
                visible: root.windowModel.count > 0
                cellWidth: 280
                cellHeight: 210
                clip: true
                model: root.windowModel

                delegate: Item {
                    id: cardSlot
                    required property int windowId
                    required property string title
                    required property string appId
                    required property int workspaceIndex
                    required property bool minimized
                    required property bool activated

                    width: overviewGrid.cellWidth
                    height: overviewGrid.cellHeight

                    NovaGlassSurface {
                        anchors.fill: parent
                        anchors.margins: 10
                        elevated: true
                        dropShadow: true
                        cornerRadius: NovaTheme.cornerRadiusMedium
                        border.width: cardSlot.activated ? 2 : 1
                        border.color: cardSlot.activated ? NovaTheme.accentColor : NovaTheme.glassBorder

                        ColumnLayout {
                            anchors.fill: parent
                            anchors.margins: 12
                            spacing: 8

                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    Layout.fillWidth: true
                                    text: cardSlot.title
                                    font.pixelSize: 13
                                    font.weight: Font.DemiBold
                                    color: NovaTheme.textPrimary
                                    elide: Text.ElideRight
                                }
                                Rectangle {
                                    width: 22; height: 22; radius: 11
                                    color: closeThumbMa.containsMouse ? NovaTheme.dangerColor : NovaTheme.glassHighlight
                                    Text {
                                        anchors.centerIn: parent
                                        text: "×"
                                        font.pixelSize: 12
                                        color: closeThumbMa.containsMouse ? "#FFFFFF" : NovaTheme.textPrimary
                                    }
                                    MouseArea {
                                        id: closeThumbMa
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: root.windowModel.closeWindow(cardSlot.windowId)
                                    }
                                }
                            }

                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                radius: 10
                                color: NovaTheme.backgroundSecondary
                                border.width: 1
                                border.color: NovaTheme.glassBorder

                                Column {
                                    anchors.centerIn: parent
                                    spacing: 6
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: cardSlot.appId.length > 0 ? cardSlot.appId : "wayland-client"
                                        font.pixelSize: 12
                                        font.weight: Font.Medium
                                        color: NovaTheme.textSecondary
                                    }
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: "Space " + (cardSlot.workspaceIndex + 1) + (cardSlot.minimized ? " · Minimized" : "")
                                        font.pixelSize: 11
                                        color: NovaTheme.textMuted
                                    }
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        root.windowModel.activateWindow(cardSlot.windowId)
                                        root.closeRequested()
                                    }
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6

                                NovaButton {
                                    Layout.fillWidth: true
                                    implicitHeight: 26
                                    text: "Focus"
                                    primary: true
                                    onClicked: {
                                        root.windowModel.activateWindow(cardSlot.windowId)
                                        root.closeRequested()
                                    }
                                }
                                NovaButton {
                                    implicitWidth: 92
                                    implicitHeight: 26
                                    text: "Next Space"
                                    onClicked: {
                                        const nextWs = (cardSlot.workspaceIndex + 1) % root.windowModel.workspaceCount
                                        root.windowModel.moveWindowToWorkspace(cardSlot.windowId, nextWs)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
