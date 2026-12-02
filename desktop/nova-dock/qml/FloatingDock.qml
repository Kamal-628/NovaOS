import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem

NovaGlassSurface {
    id: root

    required property var dockModel
    property int focusedIndex: -1
    property real pointerX: -1
    property bool pointerInside: false

    signal itemTriggered(string appId)
    signal contextMenuRequested(string appId, string title, bool running, real popupX, real popupY)

    elevated: true
    dropShadow: true
    cornerRadius: NovaTheme.scaled(24)
    implicitWidth: dockRow.implicitWidth + NovaTheme.scaled(28)
    implicitHeight: NovaTheme.dockHeight

    Keys.onLeftPressed: {
        if (dockRepeater.count > 0) {
            focusedIndex = focusedIndex <= 0 ? dockRepeater.count - 1 : focusedIndex - 1
        }
    }
    Keys.onRightPressed: {
        if (dockRepeater.count > 0) {
            focusedIndex = (focusedIndex + 1) % dockRepeater.count
        }
    }
    Keys.onReturnPressed: {
        if (focusedIndex >= 0 && focusedIndex < dockRepeater.count) {
            const item = dockRepeater.itemAt(focusedIndex)
            if (item) {
                root.dockModel.activateItem(item.appId)
                root.itemTriggered(item.appId)
            }
        }
    }

    HoverHandler {
        id: dockHover
        onPointChanged: {
            root.pointerX = point.position.x
            root.pointerInside = hovered
        }
        onHoveredChanged: {
            root.pointerInside = hovered
            if (!hovered) {
                root.pointerX = -1
            }
        }
    }

    Row {
        id: dockRow
        anchors.centerIn: parent
        spacing: NovaTheme.scaled(10)

        Repeater {
            id: dockRepeater
            model: root.dockModel

            delegate: Item {
                id: iconSlot
                required property int index
                required property string appId
                required property string title
                required property string iconGlyph
                required property string iconSource
                required property string accentHex
                required property bool running
                required property int openWindows

                width: NovaTheme.scaled(48)
                height: NovaTheme.scaled(56)

                readonly property bool isCurrentActive: root.dockModel.activeAppId === appId && running
                readonly property bool activeHover: dockMa.containsMouse || root.focusedIndex === index
                readonly property real centerInDock: root.mapFromItem(iconSlot, width / 2, 0).x
                readonly property real proximityScale: {
                    if (!NovaTheme.dockMagnification || NovaTheme.reducedMotion || !root.pointerInside || root.pointerX < 0) {
                        return activeHover ? 1.10 : 1.0
                    }
                    const dist = Math.abs(root.pointerX - centerInDock)
                    const radius = NovaTheme.scaled(86)
                    if (dist >= radius) return 1.0
                    const factor = Math.cos((dist / radius) * (Math.PI / 2))
                    return 1.0 + 0.26 * factor
                }

                NovaGlassSurface {
                    id: tooltip
                    visible: iconSlot.activeHover
                    anchors.bottom: tile.top
                    anchors.bottomMargin: 12
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: tipText.implicitWidth + 20
                    height: NovaTheme.scaled(26)
                    cornerRadius: 8
                    elevated: true
                    dropShadow: true

                    Text {
                        id: tipText
                        anchors.centerIn: parent
                        text: iconSlot.openWindows > 1
                              ? (iconSlot.title + " (" + iconSlot.openWindows + ")")
                              : iconSlot.title
                        font.family: NovaTheme.fontFamilySans
                        font.pixelSize: NovaTheme.scaled(11)
                        font.weight: Font.Medium
                        color: NovaTheme.textPrimary
                    }
                }

                Item {
                    id: tile
                    width: NovaTheme.scaled(44)
                    height: NovaTheme.scaled(44)
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: Math.round(6 + (iconSlot.proximityScale - 1.0) * 28)
                    scale: dockMa.pressed ? 0.90 : iconSlot.proximityScale

                    Behavior on scale {
                        enabled: !NovaTheme.reducedMotion
                        NumberAnimation { duration: NovaTheme.animationFast; easing.type: Easing.OutCubic }
                    }
                    Behavior on anchors.bottomMargin {
                        enabled: !NovaTheme.reducedMotion
                        NumberAnimation { duration: NovaTheme.animationFast; easing.type: Easing.OutCubic }
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: 12
                        visible: iconSlot.iconSource.length === 0
                        color: iconSlot.accentHex
                        border.width: 1
                        border.color: "#44FFFFFF"

                        Text {
                            anchors.centerIn: parent
                            text: iconSlot.iconGlyph
                            font.family: NovaTheme.fontFamilySans
                            font.pixelSize: NovaTheme.scaled(15)
                            font.weight: Font.Bold
                            color: "#FFFFFF"
                        }
                    }

                    Image {
                        anchors.fill: parent
                        visible: iconSlot.iconSource.length > 0
                        source: iconSlot.iconSource
                        sourceSize.width: 64
                        sourceSize.height: 64
                        smooth: true
                        mipmap: true
                    }

                    Rectangle {
                        visible: iconSlot.openWindows > 1
                        anchors.top: parent.top
                        anchors.right: parent.right
                        anchors.margins: -3
                        width: 16; height: 16; radius: 8
                        color: NovaTheme.accentColor
                        border.width: 1
                        border.color: "#FFFFFF"

                        Text {
                            anchors.centerIn: parent
                            text: iconSlot.openWindows
                            font.pixelSize: 9
                            font.bold: true
                            color: "#FFFFFF"
                        }
                    }
                }

                Rectangle {
                    visible: iconSlot.running
                    width: iconSlot.isCurrentActive ? 14 : 5
                    height: 4
                    radius: 2
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    color: iconSlot.isCurrentActive ? NovaTheme.accentColor : NovaTheme.textPrimary
                    opacity: 0.92

                    Behavior on width {
                        enabled: !NovaTheme.reducedMotion
                        NumberAnimation { duration: NovaTheme.animationFast }
                    }
                }

                MouseArea {
                    id: dockMa
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    cursorShape: Qt.PointingHandCursor
                    onClicked: function(mouse) {
                        if (mouse.button === Qt.RightButton) {
                            const pt = iconSlot.mapToItem(null, mouse.x, 0)
                            root.contextMenuRequested(iconSlot.appId, iconSlot.title, iconSlot.running, pt.x, pt.y - 132)
                            return
                        }
                        root.dockModel.activateItem(iconSlot.appId)
                        root.itemTriggered(iconSlot.appId)
                    }
                }
            }
        }
    }
}
