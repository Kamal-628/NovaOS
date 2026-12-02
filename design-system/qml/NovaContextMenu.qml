import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Nova.DesignSystem

Item {
    id: root

    property var menuItems: []
    property bool open: false
    property real popupX: 0
    property real popupY: 0
    property int highlightedIndex: -1

    signal triggered(string actionId)
    signal closed()

    anchors.fill: parent
    visible: open
    z: 90

    function showAt(xPos, yPos, items) {
        menuItems = items
        highlightedIndex = -1
        popupX = Math.max(8, Math.min(xPos, width - menuSurface.width - 8))
        popupY = Math.max(NovaTheme.menuBarHeight + 4, Math.min(yPos, height - menuSurface.height - 8))
        open = true
        menuSurface.forceActiveFocus()
    }

    function hideMenu() {
        open = false
        highlightedIndex = -1
        closed()
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: root.hideMenu()
    }

    NovaGlassSurface {
        id: menuSurface
        x: root.popupX
        y: root.popupY
        width: 268
        height: menuCol.implicitHeight + 12
        elevated: true
        dropShadow: true
        cornerRadius: NovaTheme.cornerRadiusMedium
        focus: root.open

        Keys.onEscapePressed: root.hideMenu()
        Keys.onDownPressed: {
            if (root.menuItems.length === 0) return
            let next = root.highlightedIndex
            for (let i = 0; i < root.menuItems.length; ++i) {
                next = (next + 1) % root.menuItems.length
                const candidate = root.menuItems[next]
                if (!candidate.separator && candidate.enabled !== false) {
                    root.highlightedIndex = next
                    return
                }
            }
        }
        Keys.onUpPressed: {
            if (root.menuItems.length === 0) return
            let prev = root.highlightedIndex < 0 ? 0 : root.highlightedIndex
            for (let i = 0; i < root.menuItems.length; ++i) {
                prev = (prev - 1 + root.menuItems.length) % root.menuItems.length
                const candidate = root.menuItems[prev]
                if (!candidate.separator && candidate.enabled !== false) {
                    root.highlightedIndex = prev
                    return
                }
            }
        }
        Keys.onReturnPressed: {
            if (root.highlightedIndex >= 0 && root.highlightedIndex < root.menuItems.length) {
                const entry = root.menuItems[root.highlightedIndex]
                if (!entry.separator && entry.enabled !== false) {
                    const id = entry.actionId
                    root.hideMenu()
                    root.triggered(id)
                }
            }
        }

        Column {
            id: menuCol
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: 6
            spacing: 2

            Repeater {
                model: root.menuItems
                delegate: Item {
                    id: rowRoot
                    required property var modelData
                    required property int index

                    width: menuCol.width
                    height: modelData.separator ? 9 : 28

                    Rectangle {
                        visible: rowRoot.modelData.separator === true
                        anchors.verticalCenter: parent.verticalCenter
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        height: 1
                        color: NovaTheme.glassBorder
                    }

                    Rectangle {
                        visible: !rowRoot.modelData.separator
                        anchors.fill: parent
                        radius: 6
                        color: (itemMa.containsMouse || root.highlightedIndex === rowRoot.index)
                               ? NovaTheme.accentColor
                               : "transparent"

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 8

                            Text {
                                Layout.fillWidth: true
                                text: rowRoot.modelData.label || ""
                                font.pixelSize: 12
                                font.weight: Font.Medium
                                color: (itemMa.containsMouse || root.highlightedIndex === rowRoot.index)
                                       ? "#FFFFFF"
                                       : (rowRoot.modelData.enabled === false ? NovaTheme.textMuted : NovaTheme.textPrimary)
                                elide: Text.ElideRight
                            }

                            Text {
                                visible: (rowRoot.modelData.shortcut || "").length > 0
                                text: rowRoot.modelData.shortcut || ""
                                font.pixelSize: 11
                                color: (itemMa.containsMouse || root.highlightedIndex === rowRoot.index)
                                       ? "#E2E8F0"
                                       : NovaTheme.textMuted
                            }
                        }

                        MouseArea {
                            id: itemMa
                            anchors.fill: parent
                            hoverEnabled: true
                            enabled: rowRoot.modelData.enabled !== false
                            cursorShape: Qt.PointingHandCursor
                            ToolTip.visible: itemMa.containsMouse && (rowRoot.modelData.tooltip || "").length > 0
                            ToolTip.delay: 450
                            ToolTip.text: rowRoot.modelData.tooltip || ""
                            onEntered: root.highlightedIndex = rowRoot.index
                            onClicked: {
                                const id = rowRoot.modelData.actionId
                                root.hideMenu()
                                root.triggered(id)
                            }
                        }
                    }
                }
            }
        }
    }
}
