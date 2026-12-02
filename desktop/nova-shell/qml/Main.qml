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
    Shortcut { sequence: "Escape"; onActivated: shellController.closeOverlays() }

    // Desktop Wallpaper (Image / Dynamic Day-Night / Solid / Gradient + Layouts)
    Item {
        id: wallpaperLayer
        anchors.fill: parent

        property var activeWp: shellController.wallpaperController.effectiveWallpaperForMonitor(
                                   shellController.wallpaperController.primaryMonitorKey())

        function refreshWallpaperBinding() {
            activeWp = shellController.wallpaperController.effectiveWallpaperForMonitor(
                shellController.wallpaperController.primaryMonitorKey())
        }

        Connections {
            target: shellController.wallpaperController
            function onWallpaperChanged() { wallpaperLayer.refreshWallpaperBinding() }
            function onMonitorsChanged() { wallpaperLayer.refreshWallpaperBinding() }
        }

        readonly property string wpKind: (wallpaperLayer.activeWp && wallpaperLayer.activeWp.kind)
                                         ? wallpaperLayer.activeWp.kind : "dynamic"
        readonly property string wpLayout: (wallpaperLayer.activeWp && wallpaperLayer.activeWp.layoutMode)
                                           ? wallpaperLayer.activeWp.layoutMode : "fill"
        readonly property string wpSource: (wallpaperLayer.activeWp && wallpaperLayer.activeWp.resolvedSource)
                                           ? wallpaperLayer.activeWp.resolvedSource : ""

        Rectangle {
            anchors.fill: parent
            color: (wallpaperLayer.activeWp && wallpaperLayer.activeWp.solidColor)
                   ? wallpaperLayer.activeWp.solidColor : NovaTheme.backgroundPrimary
        }

        Rectangle {
            anchors.fill: parent
            visible: wallpaperLayer.wpKind === "gradient"
            gradient: Gradient {
                GradientStop {
                    position: 0.0
                    color: (wallpaperLayer.activeWp && wallpaperLayer.activeWp.gradientStart)
                           ? wallpaperLayer.activeWp.gradientStart : "#0F172A"
                }
                GradientStop {
                    position: 1.0
                    color: (wallpaperLayer.activeWp && wallpaperLayer.activeWp.gradientEnd)
                           ? wallpaperLayer.activeWp.gradientEnd : "#0EA5E9"
                }
            }
        }

        Image {
            anchors.fill: parent
            visible: (wallpaperLayer.wpKind === "image" || wallpaperLayer.wpKind === "dynamic")
                     && wallpaperLayer.wpSource.length > 0
            source: wallpaperLayer.wpSource
            fillMode: wallpaperLayer.wpLayout === "fit" ? Image.PreserveAspectFit
                    : wallpaperLayer.wpLayout === "stretch" ? Image.Stretch
                    : wallpaperLayer.wpLayout === "center" ? Image.Pad
                    : wallpaperLayer.wpLayout === "tile" ? Image.Tile
                    : Image.PreserveAspectCrop
            horizontalAlignment: Image.AlignHCenter
            verticalAlignment: Image.AlignVCenter
            clip: true
            smooth: true
            asynchronous: true
            opacity: visible ? 1.0 : 0.0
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
                        { label: "Change Wallpaper...", shortcut: "", actionId: "open-wallpaper-settings" },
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
                id: novaLogoMenuBtn
                iconSource: "qrc:/nova/branding/icons/nova-logo.svg"
                text: "Nova"
                emphasized: true
                toolTipText: "Nova OS System Menu"
                onTriggered: contextMenu.showAt(novaLogoMenuBtn.x, NovaTheme.menuBarHeight + 4,
                                                shellController.menuItemsForTopMenu("Nova"))
            }

            NovaMenuBarItem {
                id: activeAppMenuBtn
                objectName: "novaShellMenuButton"
                text: shellController.activeAppTitle
                emphasized: true
                toolTipText: shellController.activeAppTitle === "Nova Shell"
                             ? "Nova Shell Preferences, Appearance & Reload"
                             : shellController.activeAppTitle
                onTriggered: {
                    if (shellController.activeAppTitle === "Nova Shell") {
                        contextMenu.showAt(activeAppMenuBtn.x, NovaTheme.menuBarHeight + 4,
                                           shellController.menuItemsForTopMenu("Nova Shell"))
                    } else {
                        contextMenu.showAt(activeAppMenuBtn.x, NovaTheme.menuBarHeight + 4,
                                           shellController.menuItemsForTopMenu("Window"))
                    }
                }
            }

            Repeater {
                model: shellController.activeMenuItems
                delegate: NovaMenuBarItem {
                    id: topMenuItemBtn
                    required property string modelData
                    text: modelData
                    toolTipText: modelData === "Spaces" ? "Manage Workspaces & Mission Control"
                               : modelData === "Displays" ? "Displays & Resolution"
                               : modelData === "Window" ? "Arrange or Close Active Window"
                               : modelData === "Help" ? "Nova OS Help & Shortcuts" : ""
                    onTriggered: {
                        if (shellController.activeAppTitle === "Nova Shell") {
                            const mapped = topMenuItemBtn.mapToItem(menuBar, 0, 0)
                            contextMenu.showAt(mapped.x, NovaTheme.menuBarHeight + 4,
                                               shellController.menuItemsForTopMenu(modelData))
                        } else {
                            shellController.triggerMenuAction(modelData)
                        }
                    }
                }
            }

            Item { Layout.fillWidth: true }

            // Consistent System Indicator Cluster
            Rectangle {
                visible: shellController.showMenuBarDisplayBadge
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
                toolTipText: "Switch to next virtual Space (Ctrl+Right)"
                onTriggered: shellController.nextWorkspace()
            }

            NovaMenuBarItem {
                text: "● " + shellController.networkStatusText
                toolTipText: "Open Network & Wi-Fi Settings"
                onTriggered: shellController.openSettingsPage("network")
            }

            NovaMenuBarItem {
                id: powerIndicatorBtn
                objectName: "powerIndicatorButton"
                text: shellController.powerStatusText
                active: shellController.powerPopoverOpen
                toolTipText: shellController.powerMonitor.sourceDescription
                onTriggered: shellController.togglePowerPopover()
            }

            NovaMenuBarItem {
                text: NovaTheme.darkMode ? "☾ Dark" : "☀ Light"
                toolTipText: "Switch between Dark and Light Appearance"
                onTriggered: NovaTheme.toggleTheme()
            }

            NovaMenuBarItem {
                text: "Mission Control"
                active: shellController.missionControlOpen
                toolTipText: "Open Mission Control & Spaces Overview (F3)"
                onTriggered: shellController.toggleMissionControl()
            }

            Text {
                visible: shellController.showMenuBarClock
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
            shellController.triggerShellAction(actionId, root.desktopWorkArea, Qt.rect(0, 0, root.width, root.height))
        }
    }

    // Power Status Popover
    Item {
        visible: shellController.powerPopoverOpen
        anchors.fill: parent
        z: 70

        MouseArea {
            anchors.fill: parent
            onClicked: shellController.powerPopoverOpen = false
        }

        NovaGlassSurface {
            anchors.top: parent.top
            anchors.topMargin: NovaTheme.menuBarHeight + 8
            anchors.right: parent.right
            anchors.rightMargin: 14
            width: 310
            height: powerCol.implicitHeight + 28
            elevated: true
            dropShadow: true
            cornerRadius: NovaTheme.cornerRadiusMedium

            MouseArea { anchors.fill: parent }

            ColumnLayout {
                id: powerCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 14
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: shellController.powerMonitor.available ? "Power Source" : "Power Telemetry"
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        color: NovaTheme.textPrimary
                    }
                    Text {
                        text: shellController.powerMonitor.chargingStateText
                        font.pixelSize: 11
                        font.weight: Font.Medium
                        color: NovaTheme.accentColor
                    }
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: shellController.powerMonitor.sourceDescription
                    font.pixelSize: 12
                    color: NovaTheme.textSecondary
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: shellController.powerMonitor.batteryPresent
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; text: "Battery Level"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                        Text {
                            text: shellController.powerMonitor.batteryPercentage >= 0
                                  ? (shellController.powerMonitor.batteryPercentage + "%") : "Unknown"
                            font.family: NovaTheme.fontFamilyMono
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            color: NovaTheme.textPrimary
                        }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 6
                        radius: 3
                        color: NovaTheme.glassBorder

                        Rectangle {
                            width: shellController.powerMonitor.batteryPercentage >= 0
                                   ? parent.width * Math.max(0, Math.min(1, shellController.powerMonitor.batteryPercentage / 100.0))
                                   : 0
                            height: parent.height
                            radius: 3
                            color: NovaTheme.accentColor
                        }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Text { Layout.fillWidth: true; text: "Power Profile"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                    Text {
                        text: shellController.powerMonitor.powerProfile
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: shellController.powerMonitor.powerProfilesAvailable ? NovaTheme.textPrimary : NovaTheme.textMuted
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    NovaButton {
                        Layout.fillWidth: true
                        implicitHeight: 28
                        text: "Power Settings..."
                        primary: true
                        onClicked: shellController.openSettingsPage("power")
                    }
                    NovaButton {
                        Layout.fillWidth: true
                        implicitHeight: 28
                        text: "Performance"
                        onClicked: shellController.triggerShellAction("open-performance")
                    }
                }
            }
        }
    }

    // Nova Shell Preferences Overlay
    Item {
        visible: shellController.shellPreferencesOpen
        anchors.fill: parent
        z: 75

        MouseArea {
            anchors.fill: parent
            onClicked: shellController.shellPreferencesOpen = false
        }

        NovaGlassSurface {
            anchors.centerIn: parent
            width: 480
            height: shellPrefCol.implicitHeight + 36
            elevated: true
            dropShadow: true
            cornerRadius: NovaTheme.cornerRadiusLarge

            MouseArea { anchors.fill: parent }

            ColumnLayout {
                id: shellPrefCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 18
                spacing: 14

                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        Layout.fillWidth: true
                        text: "Nova Shell Preferences"
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        color: NovaTheme.textPrimary
                    }
                    NovaButton {
                        implicitHeight: 26
                        text: "Close"
                        onClicked: shellController.shellPreferencesOpen = false
                    }
                }

                NovaSegmentedControl {
                    Layout.fillWidth: true
                    model: ["Desktop", "Dock", "Menu Bar"]
                    currentIndex: shellController.shellPreferencesTab
                    onActivated: function(idx) { shellController.shellPreferencesTab = idx }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: shellController.shellPreferencesTab === 0
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; text: "Dark Appearance"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                        NovaSwitch {
                            checked: NovaTheme.darkMode
                            onToggled: function(val) { shellController.setDarkMode(val) }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; text: "Reduced Motion & Shadow Effects"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                        NovaSwitch {
                            checked: NovaTheme.reducedMotion
                            onToggled: function(val) { shellController.setReducedMotion(val) }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Text { text: "Glass Opacity"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                        NovaSlider {
                            Layout.fillWidth: true
                            from: 0.35; to: 0.96
                            value: NovaTheme.glassOpacity
                            onValueEdited: function(v) { shellController.setGlassOpacity(v) }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: shellController.shellPreferencesTab === 1
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; text: "Dock Hover Magnification"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                        NovaSwitch {
                            checked: NovaTheme.dockMagnification
                            onToggled: function(val) { shellController.setDockMagnification(val) }
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: "Dock items tracked: " + shellController.dockModel.count + " · Active Space: "
                              + (shellController.waylandServer.windowModel.currentWorkspace + 1)
                              + "/" + shellController.waylandServer.windowModel.workspaceCount
                        font.pixelSize: 12
                        color: NovaTheme.textSecondary
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: shellController.shellPreferencesTab === 2
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; text: "Show Display Resolution Badge"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                        NovaSwitch {
                            checked: shellController.showMenuBarDisplayBadge
                            onToggled: function(val) { shellController.showMenuBarDisplayBadge = val }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Text { Layout.fillWidth: true; text: "Show Menu Bar Clock"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                        NovaSwitch {
                            checked: shellController.showMenuBarClock
                            onToggled: function(val) { shellController.showMenuBarClock = val }
                        }
                    }
                }

                NovaButton {
                    Layout.fillWidth: true
                    text: "Open Full Appearance Settings..."
                    primary: true
                    onClicked: shellController.openSettingsPage("appearance")
                }
            }
        }
    }

    // Desktop About / Help / Shortcuts / Safe Session Confirm Dialog
    Item {
        visible: shellController.infoSheetKind.length > 0
        anchors.fill: parent
        z: 80

        MouseArea {
            anchors.fill: parent
            onClicked: shellController.closeInfoSheet()
        }

        NovaGlassSurface {
            anchors.centerIn: parent
            width: 460
            height: infoCol.implicitHeight + 36
            elevated: true
            dropShadow: true
            cornerRadius: NovaTheme.cornerRadiusLarge

            MouseArea { anchors.fill: parent }

            ColumnLayout {
                id: infoCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.margins: 18
                spacing: 12

                Text {
                    Layout.fillWidth: true
                    text: shellController.infoSheetKind === "about-nova" ? "About Nova OS"
                        : shellController.infoSheetKind === "about-desktop" ? "About Nova Desktop"
                        : shellController.infoSheetKind === "shortcuts" ? "Keyboard Shortcuts"
                        : shellController.infoSheetKind === "help" ? "Nova OS Desktop Help"
                        : "Session Action Safeguard"
                    font.pixelSize: 15
                    font.weight: Font.DemiBold
                    color: NovaTheme.textPrimary
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    lineHeight: 1.4
                    font.pixelSize: 12
                    color: NovaTheme.textSecondary
                    text: {
                        if (shellController.infoSheetKind === "about-nova") {
                            return "Nova OS (Fedora Linux x86_64 Foundation)\n"
                                 + "Compositor Backend: " + shellController.waylandServer.backendDescription + "\n"
                                 + "Display Configuration: " + shellController.waylandServer.displayModel.summaryText
                        }
                        if (shellController.infoSheetKind === "about-desktop") {
                            return "Nova Shell 0.2.0 · Qt Wayland Compositor & Nova Design System\n"
                                 + "Active Theme: " + (NovaTheme.darkMode ? "Dark" : "Light")
                                 + " · Accent: " + NovaTheme.accentColor.toString().toUpperCase() + "\n"
                                 + "Workspaces: " + shellController.waylandServer.windowModel.workspaceCount
                                 + " · Open Windows: " + shellController.waylandServer.windowModel.count
                        }
                        if (shellController.infoSheetKind === "shortcuts") {
                            return "• F3 / Ctrl+Up — Mission Control & Spaces\n"
                                 + "• Ctrl+Left / Ctrl+Right — Switch Space\n"
                                 + "• Ctrl+Space / Alt+Space — Open Launchpad\n"
                                 + "• Alt+Tab / Ctrl+Tab — Switch Window\n"
                                 + "• Ctrl+Alt+Left / Right / Return — Tile Window\n"
                                 + "• F11 — Toggle Full Screen  ·  Ctrl+Q — Close Active Window"
                        }
                        if (shellController.infoSheetKind === "help") {
                            return "Use the Nova menu for System Settings and session lock, Nova Shell for Dock/Menu Bar/Desktop preferences, Spaces or F3 to organize windows across virtual desktops, and Window shortcuts to tile or focus apps."
                        }
                        return "Host session action ('" + shellController.pendingSessionAction
                             + "') is safely isolated inside this Nova Wayland preview shell and will not reboot, shut down, or log out your host desktop."
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    NovaButton {
                        text: "Done"
                        primary: true
                        onClicked: shellController.closeInfoSheet()
                    }
                }
            }
        }
    }

    // Non-destructive In-Shell Lock Screen Overlay
    Rectangle {
        visible: shellController.lockScreenOpen
        anchors.fill: parent
        z: 95
        color: NovaTheme.darkMode ? "#E6060A14" : "#E6E2E8F0"

        MouseArea { anchors.fill: parent }

        Column {
            anchors.centerIn: parent
            spacing: 14

            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: shellController.currentTimeText
                font.pixelSize: 28
                font.weight: Font.Bold
                color: NovaTheme.textPrimary
            }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Nova Shell Locked"
                font.pixelSize: 13
                color: NovaTheme.textSecondary
            }
            NovaButton {
                anchors.horizontalCenter: parent.horizontalCenter
                text: "Unlock Nova Shell"
                primary: true
                onClicked: shellController.lockScreenOpen = false
            }
        }
    }
}
