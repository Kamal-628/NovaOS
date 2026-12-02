import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem

NovaGlassSurface {
    id: root

    property string title: "Nova Window"
    property string subtitle: ""
    property bool activeWindow: true
    property bool dragEnabled: false
    property bool resizeEnabled: false
    property bool showTileActions: false
    default property alias frameContent: bodyContainer.data

    signal closeRequested()
    signal minimizeRequested()
    signal zoomRequested()
    signal activatedRequested()
    signal movedDelta(real dx, real dy)
    signal resizedDelta(real dw, real dh)
    signal dragStarted()
    signal resizeStarted()
    signal tileRequested(int mode)

    elevated: activeWindow
    dropShadow: true
    cornerRadius: NovaTheme.cornerRadiusLarge
    border.color: activeWindow ? (NovaTheme.darkMode ? "#4AFFFFFF" : "#380F172A") : NovaTheme.glassBorder

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        Item {
            id: titleBar
            Layout.fillWidth: true
            Layout.preferredHeight: NovaTheme.scaled(38)

            MouseArea {
                id: dragArea
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton
                property point pressPos: Qt.point(0, 0)
                property bool dragTriggered: false
                onPressed: function(mouse) {
                    root.activatedRequested()
                    pressPos = Qt.point(mouse.x, mouse.y)
                    dragTriggered = false
                }
                onPositionChanged: function(mouse) {
                    if (pressed && root.dragEnabled) {
                        const dx = mouse.x - pressPos.x
                        const dy = mouse.y - pressPos.y
                        if (!dragTriggered && (Math.abs(dx) + Math.abs(dy)) >= 2) {
                            dragTriggered = true
                            root.dragStarted()
                        }
                        root.movedDelta(dx, dy)
                    }
                }
                onReleased: dragTriggered = false
                onDoubleClicked: root.zoomRequested()
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: NovaTheme.spacingM
                anchors.rightMargin: NovaTheme.spacingM
                spacing: NovaTheme.spacingS

                Row {
                    id: trafficLights
                    spacing: 8
                    property bool groupHovered: closeMa.containsMouse || minMa.containsMouse || zoomMa.containsMouse

                    Rectangle {
                        width: 12; height: 12; radius: 6
                        color: root.activeWindow ? "#FF5F57" : NovaTheme.textMuted
                        border.width: 0.75
                        border.color: root.activeWindow ? "#28000000" : "transparent"
                        opacity: closeMa.pressed ? 0.72 : 1.0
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
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.closeRequested()
                        }
                    }

                    Rectangle {
                        width: 12; height: 12; radius: 6
                        color: root.activeWindow ? "#FEBC2E" : NovaTheme.textMuted
                        border.width: 0.75
                        border.color: root.activeWindow ? "#28000000" : "transparent"
                        opacity: minMa.pressed ? 0.72 : 1.0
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
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.minimizeRequested()
                        }
                    }

                    Rectangle {
                        width: 12; height: 12; radius: 6
                        color: root.activeWindow ? "#28C840" : NovaTheme.textMuted
                        border.width: 0.75
                        border.color: root.activeWindow ? "#28000000" : "transparent"
                        opacity: zoomMa.pressed ? 0.72 : 1.0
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
                            cursorShape: Qt.PointingHandCursor
                            onClicked: root.zoomRequested()
                        }
                    }
                }

                Item { Layout.preferredWidth: 4 }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0

                    Text {
                        text: root.title
                        font.family: NovaTheme.fontFamilySans
                        font.pixelSize: NovaTheme.scaled(13)
                        font.weight: Font.DemiBold
                        color: root.activeWindow ? NovaTheme.textPrimary : NovaTheme.textSecondary
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                    Text {
                        visible: root.subtitle.length > 0
                        text: root.subtitle
                        font.family: NovaTheme.fontFamilySans
                        font.pixelSize: NovaTheme.scaled(10)
                        color: NovaTheme.textMuted
                        elide: Text.ElideRight
                        Layout.fillWidth: true
                    }
                }

                Row {
                    visible: root.showTileActions
                    spacing: 4

                    Repeater {
                        model: [
                            { label: "◧", mode: 1 },
                            { label: "◨", mode: 2 },
                            { label: "⬜", mode: 3 }
                        ]
                        delegate: Rectangle {
                            required property var modelData
                            width: 24; height: 22; radius: 6
                            color: tileMa.containsMouse ? NovaTheme.glassHighlight : "transparent"
                            Text {
                                anchors.centerIn: parent
                                text: modelData.label
                                font.pixelSize: 11
                                color: NovaTheme.textSecondary
                            }
                            MouseArea {
                                id: tileMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.tileRequested(modelData.mode)
                            }
                        }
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
            clip: true
        }
    }

    // Bottom-right corner resize grip
    Item {
        visible: root.resizeEnabled
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        width: 16
        height: 16
        z: 10

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.SizeFDiagCursor
            property point pressPos: Qt.point(0, 0)
            onPressed: function(mouse) {
                root.activatedRequested()
                pressPos = Qt.point(mouse.x, mouse.y)
                if (root.resizeEnabled) {
                    root.resizeStarted()
                }
            }
            onPositionChanged: function(mouse) {
                if (pressed && root.resizeEnabled) {
                    root.resizedDelta(mouse.x - pressPos.x, mouse.y - pressPos.y)
                }
            }
        }
    }
}
