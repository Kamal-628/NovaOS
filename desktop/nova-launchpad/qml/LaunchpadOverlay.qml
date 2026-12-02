import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem

Item {
    id: root

    required property var launcherModel
    property bool open: false

    signal launchRequested(string appId)
    signal closeRequested()

    visible: opacity > 0.01
    opacity: open ? 1.0 : 0.0
    scale: open ? 1.0 : 0.96

    Behavior on opacity {
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }
    Behavior on scale {
        NumberAnimation { duration: 180; easing.type: Easing.OutCubic }
    }

    Rectangle {
        anchors.fill: parent
        color: NovaTheme.darkMode ? "#B8060A14" : "#CCEEF2FF"

        MouseArea {
            anchors.fill: parent
            onClicked: root.closeRequested()
        }
    }

    NovaGlassSurface {
        width: Math.min(parent.width - 120, 740)
        height: Math.min(parent.height - 150, 480)
        anchors.centerIn: parent
        elevated: true
        cornerRadius: NovaTheme.cornerRadiusLarge

        MouseArea {
            anchors.fill: parent
            onClicked: {}
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 28
            spacing: 22

            RowLayout {
                Layout.fillWidth: true

                Text {
                    text: "Applications"
                    font.pixelSize: 20
                    font.weight: Font.Bold
                    color: NovaTheme.textPrimary
                }

                Item { Layout.fillWidth: true }

                NovaTextField {
                    id: searchInput
                    Layout.preferredWidth: 260
                    placeholderText: "Search apps..."
                    onTextChanged: root.launcherModel.filterText = text
                }
            }

            GridView {
                id: appGrid
                Layout.fillWidth: true
                Layout.fillHeight: true
                cellWidth: 132
                cellHeight: 118
                clip: true
                model: root.launcherModel

                delegate: Item {
                    id: cell
                    required property string appId
                    required property string name
                    required property string category
                    required property string iconGlyph
                    required property string accentHex
                    required property bool implemented

                    width: appGrid.cellWidth
                    height: appGrid.cellHeight

                    Column {
                        anchors.centerIn: parent
                        spacing: 8

                        Rectangle {
                            width: 60
                            height: 60
                            radius: 16
                            anchors.horizontalCenter: parent.horizontalCenter
                            color: cell.accentHex
                            scale: cellMa.containsMouse ? 1.08 : 1.0
                            border.width: 1
                            border.color: "#40FFFFFF"

                            Behavior on scale {
                                NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                            }

                            Text {
                                anchors.centerIn: parent
                                text: cell.iconGlyph
                                font.pixelSize: 20
                                font.weight: Font.Bold
                                color: "#FFFFFF"
                            }
                        }

                        Text {
                            width: 116
                            horizontalAlignment: Text.AlignHCenter
                            text: cell.name
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: NovaTheme.textPrimary
                            elide: Text.ElideRight
                        }

                        Text {
                            width: 116
                            horizontalAlignment: Text.AlignHCenter
                            text: cell.implemented ? cell.category : (cell.category + " · Planned")
                            font.pixelSize: 10
                            color: NovaTheme.textMuted
                            elide: Text.ElideRight
                        }
                    }

                    MouseArea {
                        id: cellMa
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            root.launchRequested(cell.appId)
                            root.closeRequested()
                        }
                    }
                }
            }
        }
    }
}
