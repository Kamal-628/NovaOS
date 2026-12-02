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

    onOpenChanged: {
        if (open) {
            appGrid.currentIndex = appGrid.count > 0 ? 0 : -1
            searchInput.forceActiveFocus()
        }
    }

    Keys.onEscapePressed: root.closeRequested()

    Rectangle {
        anchors.fill: parent
        color: NovaTheme.darkMode ? "#BD060A14" : "#D4EEF2FF"

        MouseArea {
            anchors.fill: parent
            onClicked: root.closeRequested()
        }
    }

    NovaGlassSurface {
        width: Math.min(parent.width - 100, 820)
        height: Math.min(parent.height - 130, 540)
        anchors.centerIn: parent
        elevated: true
        dropShadow: true
        cornerRadius: NovaTheme.cornerRadiusLarge

        MouseArea {
            anchors.fill: parent
            onClicked: {}
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 26
            spacing: 16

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
                    Keys.onEscapePressed: root.closeRequested()
                    Keys.onDownPressed: appGrid.forceActiveFocus()
                    Keys.onReturnPressed: {
                        if (appGrid.count > 0) {
                            const idx = appGrid.currentIndex >= 0 ? appGrid.currentIndex : 0
                            appGrid.currentIndex = idx
                            if (appGrid.currentItem) {
                                root.launchRequested(appGrid.currentItem.appId)
                                root.closeRequested()
                            }
                        }
                    }
                }
            }

            // Category filter pills
            Flow {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: root.launcherModel.categories
                    delegate: Rectangle {
                        required property string modelData
                        property bool selected: root.launcherModel.activeCategory === modelData

                        width: catText.implicitWidth + 20
                        height: 26
                        radius: 13
                        color: selected ? NovaTheme.accentColor : NovaTheme.glassFill
                        border.width: 1
                        border.color: selected ? NovaTheme.accentColor : NovaTheme.glassBorder

                        Text {
                            id: catText
                            anchors.centerIn: parent
                            text: modelData
                            font.pixelSize: 11
                            font.weight: Font.Medium
                            color: selected ? "#FFFFFF" : NovaTheme.textSecondary
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.launcherModel.activeCategory = modelData
                        }
                    }
                }
            }

            GridView {
                id: appGrid
                Layout.fillWidth: true
                Layout.fillHeight: true
                cellWidth: 138
                cellHeight: 118
                clip: true
                keyNavigationEnabled: true
                model: root.launcherModel

                Keys.onEscapePressed: root.closeRequested()
                Keys.onReturnPressed: {
                    if (currentItem) {
                        root.launchRequested(currentItem.appId)
                        root.closeRequested()
                    }
                }

                delegate: Item {
                    id: cell
                    required property int index
                    required property string appId
                    required property string name
                    required property string category
                    required property string iconGlyph
                    required property string iconSource
                    required property string accentHex
                    required property bool implemented

                    width: appGrid.cellWidth
                    height: appGrid.cellHeight

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 4
                        radius: 14
                        color: (cellMa.containsMouse || appGrid.currentIndex === cell.index)
                               ? NovaTheme.glassHighlight
                               : "transparent"
                    }

                    Column {
                        anchors.centerIn: parent
                        spacing: 7

                        Item {
                            width: 56
                            height: 56
                            anchors.horizontalCenter: parent.horizontalCenter
                            scale: cellMa.containsMouse ? 1.08 : 1.0

                            Behavior on scale {
                                NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                            }

                            Rectangle {
                                anchors.fill: parent
                                radius: 15
                                visible: cell.iconSource.length === 0
                                color: cell.accentHex
                                border.width: 1
                                border.color: "#40FFFFFF"

                                Text {
                                    anchors.centerIn: parent
                                    text: cell.iconGlyph
                                    font.pixelSize: 19
                                    font.weight: Font.Bold
                                    color: "#FFFFFF"
                                }
                            }

                            Image {
                                anchors.fill: parent
                                visible: cell.iconSource.length > 0
                                source: cell.iconSource
                                sourceSize.width: 64
                                sourceSize.height: 64
                                smooth: true
                                mipmap: true
                            }
                        }

                        Text {
                            width: 118
                            horizontalAlignment: Text.AlignHCenter
                            text: cell.name
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: NovaTheme.textPrimary
                            elide: Text.ElideRight
                        }

                        Text {
                            width: 118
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
