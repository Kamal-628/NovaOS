import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem

Window {
    id: root
    width: 860
    height: 560
    minimumWidth: 720
    minimumHeight: 460
    visible: true
    title: "Nova System Settings"
    color: NovaTheme.backgroundPrimary

    property int currentTab: 0

    NovaWindowFrame {
        anchors.fill: parent
        anchors.margins: 12
        title: "System Settings"
        subtitle: "Nova OS Configuration"
        onCloseRequested: root.close()
        onMinimizeRequested: root.showMinimized()
        onZoomRequested: root.visibility === Window.Maximized ? root.showNormal() : root.showMaximized()

        RowLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 16

            // Sidebar
            NovaGlassSurface {
                Layout.preferredWidth: 210
                Layout.fillHeight: true
                cornerRadius: NovaTheme.cornerRadiusMedium

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 6

                    Repeater {
                        model: ["Appearance", "About System"]
                        delegate: Rectangle {
                            required property string modelData
                            required property int index

                            Layout.fillWidth: true
                            Layout.preferredHeight: 36
                            radius: NovaTheme.cornerRadiusSmall
                            color: root.currentTab === index ? NovaTheme.accentColor : "transparent"

                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: 12
                                text: modelData
                                font.pixelSize: 13
                                font.weight: Font.Medium
                                color: root.currentTab === index ? "#FFFFFF" : NovaTheme.textPrimary
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.currentTab = index
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }
                }
            }

            // Content Pane
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: 14

                NovaCard {
                    visible: root.currentTab === 0
                    Layout.fillWidth: true
                    heading: "Appearance & Nova Glass"

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Text {
                            text: "Theme Mode:"
                            font.pixelSize: 13
                            color: NovaTheme.textSecondary
                        }

                        NovaButton {
                            text: "Dark"
                            primary: NovaTheme.darkMode
                            onClicked: NovaTheme.darkMode = true
                        }

                        NovaButton {
                            text: "Light"
                            primary: !NovaTheme.darkMode
                            onClicked: NovaTheme.darkMode = false
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Text {
                            text: "Glass Opacity:"
                            font.pixelSize: 13
                            color: NovaTheme.textSecondary
                        }

                        NovaButton {
                            text: "Airy (0.62)"
                            onClicked: NovaTheme.glassOpacity = 0.62
                        }

                        NovaButton {
                            text: "Balanced (0.76)"
                            onClicked: NovaTheme.glassOpacity = 0.76
                        }

                        NovaButton {
                            text: "Dense (0.90)"
                            onClicked: NovaTheme.glassOpacity = 0.90
                        }
                    }
                }

                NovaCard {
                    visible: root.currentTab === 1
                    Layout.fillWidth: true
                    heading: "Host System Information"

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 16
                        rowSpacing: 8

                        Text { text: "Base OS"; font.pixelSize: 12; color: NovaTheme.textMuted }
                        Text { text: systemInfo.osPrettyName; font.pixelSize: 13; color: NovaTheme.textPrimary }

                        Text { text: "Kernel"; font.pixelSize: 12; color: NovaTheme.textMuted }
                        Text { text: systemInfo.kernelVersion; font.pixelSize: 13; color: NovaTheme.textPrimary }

                        Text { text: "Architecture"; font.pixelSize: 12; color: NovaTheme.textMuted }
                        Text { text: systemInfo.architecture; font.pixelSize: 13; color: NovaTheme.textPrimary }

                        Text { text: "Hostname"; font.pixelSize: 12; color: NovaTheme.textMuted }
                        Text { text: systemInfo.hostName; font.pixelSize: 13; color: NovaTheme.textPrimary }

                        Text { text: "Qt Runtime"; font.pixelSize: 12; color: NovaTheme.textMuted }
                        Text { text: systemInfo.qtVersion; font.pixelSize: 13; color: NovaTheme.textPrimary }
                    }
                }

                Item { Layout.fillHeight: true }
            }
        }
    }
}
