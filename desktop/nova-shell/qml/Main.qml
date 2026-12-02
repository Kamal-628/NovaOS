import QtQuick
import QtQuick.Layouts
import QtWayland.Compositor
import Nova.DesignSystem
import Nova.Dock
import Nova.Launchpad

Window {
    id: root
    width: 1280
    height: 800
    minimumWidth: 960
    minimumHeight: 620
    visible: true
    title: "Nova OS — Wayland Desktop Shell"
    color: NovaTheme.backgroundPrimary

    readonly property rect desktopWorkArea: Qt.rect(
        0,
        NovaTheme.menuBarHeight,
        root.width,
        Math.max(300, root.height - NovaTheme.menuBarHeight - NovaTheme.dockHeight - 22)
    )

    Component.onCompleted: {
        shellController.waylandServer.setWorkArea(desktopWorkArea)
        shellController.initializeCompositor(root)
    }

    onDesktopWorkAreaChanged: {
        shellController.waylandServer.setWorkArea(desktopWorkArea)
    }

    // Global Keyboard Shortcuts
    Shortcut { sequence: "Ctrl+Space"; onActivated: shellController.toggleLaunchpad() }
    Shortcut { sequence: "Alt+Space"; onActivated: shellController.toggleLaunchpad() }
    Shortcut { sequence: "F3"; onActivated: shellController.toggleMissionControl() }
    Shortcut { sequence: "Ctrl+Up"; onActivated: shellController.toggleMissionControl() }
    Shortcut { sequence: "Ctrl+Left"; onActivated: shellController.previousWorkspace() }
    Shortcut { sequence: "Ctrl+Right"; onActivated: shellController.nextWorkspace() }
    Shortcut { sequence: "Alt+Tab"; onActivated: shellController.toggleAppSwitcher() }
    Shortcut { sequence: "Ctrl+Tab"; onActivated: shellController.toggleAppSwitcher() }
    Shortcut { sequence: "Ctrl+Alt+Left"; onActivated: shellController.tileActiveWindow(1, root.desktopWorkArea) }
    Shortcut { sequence: "Ctrl+Alt+Right"; onActivated: shellController.tileActiveWindow(2, root.desktopWorkArea) }
    Shortcut { sequence: "Ctrl+Alt+Return"; onActivated: shellController.tileActiveWindow(3, root.desktopWorkArea) }
    Shortcut { sequence: "F11"; onActivated: shellController.toggleActiveFullscreen(Qt.rect(0, 0, root.width, root.height)) }
    Shortcut { sequence: "Ctrl+Q"; onActivated: shellController.closeActiveWindow() }

    // Desktop Wallpaper (Smooth Light/Dark Crossfade) + Right-Click Context Menu
    Item {
        id: wallpaperLayer
        anchors.fill: parent

        Image {
            anchors.fill: parent
            source: "qrc:/nova/branding/wallpapers/nova-aurora-light.svg"
            fillMode: Image.PreserveAspectCrop
            smooth: true
            opacity: NovaTheme.darkMode ? 0.0 : 1.0
            Behavior on opacity {
                enabled: !NovaTheme.reducedMotion
                NumberAnimation { duration: NovaTheme.animationNormal }
            }
        }

        Image {
            anchors.fill: parent
            source: "qrc:/nova/branding/wallpapers/nova-aurora-dark.svg"
            fillMode: Image.PreserveAspectCrop
            smooth: true
            opacity: NovaTheme.darkMode ? 1.0 : 0.0
            Behavior on opacity {
                enabled: !NovaTheme.reducedMotion
                NumberAnimation { duration: NovaTheme.animationNormal }
            }
        }

        // Subtle top readability scrim under global menu bar
        Rectangle {
            anchors.top: parent.top
            anchors.left: parent.left
            anchors.right: parent.right
            height: NovaTheme.menuBarHeight + 24
            gradient: Gradient {
                GradientStop { position: 0.0; color: NovaTheme.darkMode ? "#40000000" : "#22FFFFFF" }
                GradientStop { position: 1.0; color: "transparent" }
            }
        }

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton | Qt.LeftButton
            onClicked: function(mouse) {
                shellController.appSwitcherOpen = false
                if (mouse.button === Qt.RightButton) {
                    contextMenu.showAt(mouse.x, mouse.y, [
                        { label: "Open System Settings", shortcut: "", actionId: "open-settings" },
                        { label: "Open Launchpad", shortcut: "Ctrl+Space", actionId: "open-launchpad" },
                        { label: "Mission Control", shortcut: "F3", actionId: "toggle-mission-control" },
                        { separator: true },
                        { label: "New Workspace", shortcut: "", actionId: "add-workspace" },
                        { label: NovaTheme.darkMode ? "Switch to Light Appearance" : "Switch to Dark Appearance", shortcut: "", actionId: "toggle-theme" }
                    ])
                }
            }
        }
    }

    // Global Menu Bar (hidden when an app enters fullscreen)
    NovaGlassSurface {
        id: menuBar
        visible: !shellController.waylandServer.windowModel.anyWindowFullscreen
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: NovaTheme.menuBarHeight
        cornerRadius: 0
        elevated: true
        z: 60

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 12
            spacing: 2

            NovaMenuBarItem {
                iconSource: "qrc:/nova/branding/icons/nova-logo.svg"
                text: "Nova"
                emphasized: true
                onTriggered: {
                    contextMenu.showAt(10, NovaTheme.menuBarHeight + 4, [
                        { label: "System Settings...", shortcut: "", actionId: "open-settings" },
                        { label: "Mission Control", shortcut: "F3", actionId: "toggle-mission-control" },
                        { label: "Launchpad", shortcut: "Ctrl+Space", actionId: "open-launchpad" },
                        { separator: true },
                        { label: "Tile Window Left", shortcut: "Ctrl+Alt+←", actionId: "tile-left", enabled: shellController.waylandServer.windowModel.activeWindowId >= 0 },
                        { label: "Tile Window Right", shortcut: "Ctrl+Alt+→", actionId: "tile-right", enabled: shellController.waylandServer.windowModel.activeWindowId >= 0 },
                        { label: "Toggle Fullscreen", shortcut: "F11", actionId: "toggle-fullscreen", enabled: shellController.waylandServer.windowModel.activeWindowId >= 0 }
                    ])
                }
            }

            NovaMenuBarItem {
                text: shellController.activeAppTitle
                emphasized: true
                onTriggered: shellController.toggleMissionControl()
            }

            Repeater {
                model: shellController.activeMenuItems
                delegate: NovaMenuBarItem {
                    required property string modelData
                    text: modelData
                    onTriggered: shellController.triggerMenuAction(modelData)
                }
            }

            Item { Layout.fillWidth: true }

            // Consistent System Indicator Cluster
            Rectangle {
                Layout.preferredHeight: NovaTheme.menuBarHeight - 8
                Layout.preferredWidth: displayBadgeText.implicitWidth + 14
                radius: 6
                color: NovaTheme.glassFill
                border.width: 0.75
                border.color: NovaTheme.glassBorder

                Text {
                    id: displayBadgeText
                    anchors.centerIn: parent
                    text: shellController.waylandServer.displayModel.summaryText
                    font.family: NovaTheme.fontFamilySans
                    font.pixelSize: NovaTheme.scaled(11)
                    color: NovaTheme.textSecondary
                }
            }

            NovaMenuBarItem {
                text: "Space " + (shellController.waylandServer.windowModel.currentWorkspace + 1)
                      + "/" + shellController.waylandServer.windowModel.workspaceCount
                onTriggered: shellController.nextWorkspace()
            }

            NovaMenuBarItem {
                text: "● " + shellController.networkStatusText
                onTriggered: shellController.activateApplication("nova-settings")
            }

            NovaMenuBarItem {
                text: shellController.powerStatusText
                onTriggered: shellController.activateApplication("nova-settings")
            }

            NovaMenuBarItem {
                text: NovaTheme.darkMode ? "☾ Dark" : "☀ Light"
                onTriggered: NovaTheme.toggleTheme()
            }

            NovaMenuBarItem {
                text: "Mission Control"
                active: shellController.missionControlOpen
                onTriggered: shellController.toggleMissionControl()
            }

            Text {
                text: shellController.currentTimeText
                font.family: NovaTheme.fontFamilySans
                font.pixelSize: NovaTheme.scaled(12)
                font.weight: Font.DemiBold
                color: NovaTheme.textPrimary
                Layout.leftMargin: 6
            }
        }
    }

    // Empty-Workspace Welcome & Wayland Session Card (auto-hides when real Wayland windows are open)
    NovaWindowFrame {
        visible: shellController.waylandServer.windowModel.windowCountInWorkspace(
                     shellController.waylandServer.windowModel.currentWorkspace) === 0
        width: Math.min(parent.width - 140, 740)
        height: 360
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -20
        title: "Nova OS Wayland Desktop"
        subtitle: shellController.waylandServer.backendDescription
        z: 5

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 22
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                NovaCard {
                    Layout.fillWidth: true
                    heading: "Compositor & Wayland Integration"

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: "• Active Backend: " + shellController.waylandServer.backendDescription + "\n"
                            + "• XDG Shell + Server-Side Decorations + XDG Output + org_kde_kwin_appmenu active.\n"
                            + "• Launch System Settings or any installed Wayland app from the Dock/Launchpad; "
                            + "it renders directly inside this compositor with Mission Control, tiling, and Spaces."
                        font.pixelSize: 12
                        lineHeight: 1.38
                        color: NovaTheme.textSecondary
                    }
                }

                NovaCard {
                    Layout.preferredWidth: 230
                    heading: "Quick Actions"

                    NovaButton {
                        Layout.fillWidth: true
                        text: "Open System Settings"
                        primary: true
                        onClicked: shellController.activateApplication("nova-settings")
                    }
                    NovaButton {
                        Layout.fillWidth: true
                        text: "Open Launchpad"
                        onClicked: shellController.toggleLaunchpad()
                    }
                    NovaButton {
                        Layout.fillWidth: true
                        text: NovaTheme.darkMode ? "Light Mode" : "Dark Mode"
                        onClicked: NovaTheme.toggleTheme()
                    }
                }
            }

            NovaGlassSurface {
                Layout.fillWidth: true
                Layout.preferredHeight: 42
                cornerRadius: NovaTheme.cornerRadiusSmall

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: 12
                    text: shellController.statusBanner
                    font.pixelSize: 12
                    color: NovaTheme.textPrimary
                    elide: Text.ElideRight
                }
            }
        }
    }

    // Live Wayland Client Window Stage
    Item {
        id: windowStage
        anchors.fill: parent
        z: 15

        Repeater {
            model: shellController.waylandServer.windowModel
            delegate: Item {
                id: winContainer
                required property int windowId
                required property string title
                required property string appId
                required property bool activated
                required property bool maximized
                required property bool fullscreen
                required property bool minimized
                required property int workspaceIndex
                required property int winX
                required property int winY
                required property int winWidth
                required property int winHeight
                required property bool serverDecorated
                required property var xdgSurface

                visible: !minimized && workspaceIndex === shellController.waylandServer.windowModel.currentWorkspace
                x: fullscreen ? 0 : winX
                y: fullscreen ? 0 : winY
                width: fullscreen ? root.width : winWidth
                height: fullscreen ? root.height : winHeight
                z: activated ? 25 : 16

                Behavior on x { enabled: !NovaTheme.reducedMotion; NumberAnimation { duration: NovaTheme.animationFast; easing.type: Easing.OutCubic } }
                Behavior on y { enabled: !NovaTheme.reducedMotion; NumberAnimation { duration: NovaTheme.animationFast; easing.type: Easing.OutCubic } }
                Behavior on width { enabled: !NovaTheme.reducedMotion; NumberAnimation { duration: NovaTheme.animationFast; easing.type: Easing.OutCubic } }
                Behavior on height { enabled: !NovaTheme.reducedMotion; NumberAnimation { duration: NovaTheme.animationFast; easing.type: Easing.OutCubic } }

                NovaWindowFrame {
                    id: winFrame
                    anchors.fill: parent
                    visible: !winContainer.fullscreen && winContainer.serverDecorated
                    activeWindow: winContainer.activated
                    dragEnabled: !winContainer.maximized
                    resizeEnabled: !winContainer.maximized
                    showTileActions: true
                    title: winContainer.title
                    subtitle: winContainer.appId

                    onActivatedRequested: shellController.waylandServer.windowModel.activateWindow(winContainer.windowId)
                    onCloseRequested: shellController.waylandServer.windowModel.closeWindow(winContainer.windowId)
                    onMinimizeRequested: shellController.waylandServer.windowModel.toggleMinimize(winContainer.windowId)
                    onZoomRequested: shellController.waylandServer.windowModel.toggleMaximize(winContainer.windowId, root.desktopWorkArea)
                    onTileRequested: function(mode) {
                        shellController.waylandServer.windowModel.tileWindow(winContainer.windowId, mode, root.desktopWorkArea)
                    }
                    onMovedDelta: function(dx, dy) {
                        const nx = Math.max(0, Math.min(root.width - 120, winContainer.winX + dx))
                        const ny = Math.max(NovaTheme.menuBarHeight, Math.min(root.height - 90, winContainer.winY + dy))
                        shellController.waylandServer.windowModel.setWindowGeometry(
                            winContainer.windowId,
                            Qt.rect(nx, ny, winContainer.winWidth, winContainer.winHeight)
                        )
                    }
                    onResizedDelta: function(dw, dh) {
                        const nw = Math.max(420, Math.min(root.width - winContainer.winX, winContainer.winWidth + dw))
                        const nh = Math.max(300, Math.min(root.height - winContainer.winY - 12, winContainer.winHeight + dh))
                        shellController.waylandServer.windowModel.setWindowGeometry(
                            winContainer.windowId,
                            Qt.rect(winContainer.winX, winContainer.winY, nw, nh)
                        )
                    }

                    ShellSurfaceItem {
                        anchors.fill: parent
                        shellSurface: winContainer.xdgSurface
                        moveItem: winContainer
                        focusOnClick: true
                    }
                }

                // Frameless/CSD or Fullscreen Surface
                ShellSurfaceItem {
                    anchors.fill: parent
                    visible: winContainer.fullscreen || !winContainer.serverDecorated
                    shellSurface: winContainer.xdgSurface
                    moveItem: winContainer
                    focusOnClick: true
                }
            }
        }
    }

    // Crash Recovery Toast
    NovaGlassSurface {
        visible: shellController.waylandServer.hasCrashBanner
        anchors.top: menuBar.bottom
        anchors.topMargin: 12
        anchors.right: parent.right
        anchors.rightMargin: 16
        width: 420
        height: 74
        elevated: true
        dropShadow: true
        cornerRadius: NovaTheme.cornerRadiusMedium
        z: 85

        RowLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 10

            Text {
                Layout.fillWidth: true
                text: shellController.waylandServer.lastCrashMessage
                wrapMode: Text.WordWrap
                font.pixelSize: 12
                color: NovaTheme.textPrimary
            }

            NovaButton {
                text: "Relaunch"
                primary: true
                implicitHeight: 28
                onClicked: shellController.waylandServer.relaunchLastCrashed()
            }

            NovaButton {
                text: "Dismiss"
                implicitHeight: 28
                onClicked: shellController.waylandServer.dismissCrashBanner()
            }
        }
    }

    // Launchpad Overlay
    LaunchpadOverlay {
        anchors.fill: parent
        anchors.topMargin: NovaTheme.menuBarHeight
        z: 50
        launcherModel: shellController.launcherModel
        open: shellController.launchpadOpen
        onLaunchRequested: function(appId) {
            shellController.activateApplication(appId)
        }
        onCloseRequested: shellController.launchpadOpen = false
    }

    // Mission Control Overview
    MissionControlView {
        anchors.fill: parent
        anchors.topMargin: NovaTheme.menuBarHeight
        z: 52
        windowModel: shellController.waylandServer.windowModel
        open: shellController.missionControlOpen
        onWorkspaceSelected: function(idx) {
            shellController.switchWorkspace(idx)
        }
        onCloseRequested: shellController.missionControlOpen = false
    }

    // Application Switcher HUD
    AppSwitcherOverlay {
        windowModel: shellController.waylandServer.windowModel
        open: shellController.appSwitcherOpen
        onCloseRequested: shellController.appSwitcherOpen = false
    }

    // Floating Dock
    FloatingDock {
        id: dock
        visible: !shellController.waylandServer.windowModel.anyWindowFullscreen
        z: 55
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 12
        dockModel: shellController.dockModel
        onContextMenuRequested: function(appId, title, running, popupX, popupY) {
            contextMenu.showAt(popupX, popupY, [
                { label: running ? ("Focus " + title) : ("Open " + title), shortcut: "", actionId: "dock-open:" + appId },
                { label: "Show in Mission Control", shortcut: "F3", actionId: "toggle-mission-control", enabled: running },
                { separator: true },
                { label: "Tile Active Left", shortcut: "", actionId: "tile-left", enabled: running },
                { label: "Tile Active Right", shortcut: "", actionId: "tile-right", enabled: running },
                { label: "Close Active Window", shortcut: "", actionId: "close-active", enabled: running }
            ])
        }
    }

    // Global Context Menu
    NovaContextMenu {
        id: contextMenu
        onTriggered: function(actionId) {
            if (actionId === "open-settings") {
                shellController.activateApplication("nova-settings")
            } else if (actionId === "open-launchpad") {
                shellController.toggleLaunchpad()
            } else if (actionId === "toggle-mission-control") {
                shellController.toggleMissionControl()
            } else if (actionId === "add-workspace") {
                const ws = shellController.waylandServer.windowModel.addWorkspace()
                shellController.switchWorkspace(ws)
            } else if (actionId === "toggle-theme") {
                NovaTheme.toggleTheme()
            } else if (actionId === "tile-left") {
                shellController.tileActiveWindow(1, root.desktopWorkArea)
            } else if (actionId === "tile-right") {
                shellController.tileActiveWindow(2, root.desktopWorkArea)
            } else if (actionId === "toggle-fullscreen") {
                shellController.toggleActiveFullscreen(Qt.rect(0, 0, root.width, root.height))
            } else if (actionId === "close-active") {
                shellController.closeActiveWindow()
            } else if (actionId.startsWith("dock-open:")) {
                shellController.activateApplication(actionId.slice(10))
            }
        }
    }
}
