import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem

NovaGlassSurface {
    id: root

    property string title: "Nova Window"
    property string subtitle: ""
    property bool activeWindow: true
    default property alias contentData: bodyContainer.data

    signal closeRequested()
    signal minimizeRequested()
    signal zoomRequested()

    elevated: true
    cornerRadius: NovaTheme.cornerRadiusLarge

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Item {
            id: titleBar
            Layout.fillWidth: true
            Layout.preferredHeight: 42

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 14
                spacing: 8

                Row {
                    id: trafficLights
                    spacing: 8
                    property bool groupHovered: closeMa.containsMouse || minMa.containsMouse || zoomMa.containsMouse

                    Rectangle {
                        width: 12; height: 12; radius: 6
                        color: root.activeWindow ? "#FF5F57" : NovaTheme.textMuted
                        opacity: closeMa.pressed ? 0.75 : 1.0
                        Text {
                            anchors.centerIn: parent
                            visible: trafficLights.groupHovered
                            text: "×"
                            font.pixelSize: 9
                            font.bold: true
                            color: "#4A0505"
                        }
                        MouseArea {
                            id: closeMa
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: root.closeRequested()
                        }
                    }

                    Rectangle {
                        width: 12; height: 12; radius: 6
                        color: root.activeWindow ? "#FEBC2E" : NovaTheme.textMuted
                        opacity: minMa.pressed ? 0.75 : 1.0
                        Text {
                            anchors.centerIn: parent
                            visible: trafficLights.groupHovered
                            text: "−"
                            font.pixelSize: 9
                            font.bold: true
                            color: "#4A3200"
                        }
                        MouseArea {
                            id: minMa
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: root.minimizeRequested()
                        }
                    }

                    Rectangle {
                        width: 12; height: 12; radius: 6
                        color: root.activeWindow ? "#28C840" : NovaTheme.textMuted
                        opacity: zoomMa.pressed ? 0.75 : 1.0
                        Text {
                            anchors.centerIn: parent
                            visible: trafficLights.groupHovered
                            text: "+"
                            font.pixelSize: 9
                            font.bold: true
                            color: "#053B0F"
                        }
                        MouseArea {
                            id: zoomMa
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: root.zoomRequested()
                        }
                    }
                }

                Item { Layout.preferredWidth: 8 }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0

                    Text {
                        text: root.title
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: NovaTheme.textPrimary
                        elide: Text.ElideRight
                    }
                    Text {
                        visible: root.subtitle.length > 0
                        text: root.subtitle
                        font.pixelSize: 10
                        color: NovaTheme.textMuted
                        elide: Text.ElideRight
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                height: 1
                color: NovaTheme.glassBorder
            }
        }

        Item {
            id: bodyContainer
            Layout.fillWidth: true
            Layout.fillHeight: true
        }
    }
}
