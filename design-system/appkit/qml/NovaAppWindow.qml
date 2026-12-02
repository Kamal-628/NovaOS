import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem

Window {
    id: root

    property string frameTitle: title
    property string frameSubtitle: ""
    property var menuItems: []
    default property alias appContent: bodySlot.data

    // True when hosted inside NovaWaylandServer, which wraps SSD surfaces in a single outer NovaWindowFrame.
    readonly property bool compositorDecorated:
        (typeof novaCompositorDecorated !== "undefined") ? Boolean(novaCompositorDecorated) : false
    readonly property bool showClientFrame: !compositorDecorated

    signal menuTriggered(string actionId)
    signal preferencesRequested()

    visible: true
    flags: showClientFrame ? (Qt.Window | Qt.FramelessWindowHint) : Qt.Window
    color: showClientFrame ? "transparent" : NovaTheme.backgroundPrimary

    Shortcut { sequence: "Ctrl+Q"; onActivated: root.close() }
    Shortcut { sequence: "Ctrl+W"; onActivated: root.close() }
    Shortcut { sequence: "Ctrl+,"; onActivated: root.preferencesRequested() }
    Shortcut {
        sequence: "F11"
        enabled: root.showClientFrame
        onActivated: root.visibility === Window.FullScreen ? root.showNormal() : root.showFullScreen()
    }

    NovaWindowFrame {
        id: clientFrame
        anchors.fill: parent
        anchors.margins: (root.visibility === Window.Maximized || root.visibility === Window.FullScreen) ? 0 : 8
        visible: root.showClientFrame
        dragEnabled: root.visibility === Window.Windowed
        resizeEnabled: root.visibility === Window.Windowed
        title: root.frameTitle
        subtitle: root.frameSubtitle
        onDragStarted: root.startSystemMove()
        onResizeStarted: root.startSystemResize(Qt.RightEdge | Qt.BottomEdge)
        onCloseRequested: root.close()
        onMinimizeRequested: root.showMinimized()
        onZoomRequested: root.visibility === Window.Maximized ? root.showNormal() : root.showMaximized()
    }

    Item {
        id: chromeContainer
        readonly property int frameInset:
            root.showClientFrame
                ? ((root.visibility === Window.Maximized || root.visibility === Window.FullScreen) ? 0 : 8)
                : 0
        anchors.fill: parent
        anchors.leftMargin: frameInset + (root.showClientFrame ? 1 : 0)
        anchors.rightMargin: frameInset + (root.showClientFrame ? 1 : 0)
        anchors.bottomMargin: frameInset + (root.showClientFrame ? 1 : 0)
        anchors.topMargin: frameInset + (root.showClientFrame ? NovaTheme.scaled(38) : 0)
        z: 1

        ColumnLayout {
            anchors.fill: parent
            spacing: 0

            // Optional in-app menu strip when running standalone outside global DBusMenu
            Rectangle {
                visible: root.menuItems.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: 28
                color: NovaTheme.glassFill

                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.leftMargin: 10
                    spacing: 4

                    Repeater {
                        model: root.menuItems
                        delegate: NovaMenuBarItem {
                            required property var modelData
                            text: modelData.label || ""
                            onTriggered: root.menuTriggered(modelData.actionId || "")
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
                id: bodySlot
                Layout.fillWidth: true
                Layout.fillHeight: true
            }
        }
    }
}
