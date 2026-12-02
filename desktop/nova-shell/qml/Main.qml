import QtQuick
import QtQuick.Layouts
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
    title: "Nova Shell — Development Prototype"
    color: NovaTheme.backgroundPrimary

    property bool showWorkspaceWindow: true

    // Desktop Background (Light/Dark animated layered gradient)
    Rectangle {
        id: wallpaper
        anchors.fill: parent
        gradient: Gradient {
            GradientStop { position: 0.0; color: NovaTheme.darkMode ? "#070B19" : "#DCEFFE" }
            GradientStop { position: 0.55; color: NovaTheme.darkMode ? "#0F172A" : "#EEF2FF" }
            GradientStop { position: 1.0; color: NovaTheme.darkMode ? "#1E1B4B" : "#F3E8FF" }
        }

        Rectangle {
            width: 560; height: 560; radius: 280
            x: parent.width * 0.14
            y: parent.height * 0.14
            color: NovaTheme.accentColor
            opacity: NovaTheme.darkMode ? 0.16 : 0.22
        }

        Rectangle {
            width: 480; height: 480; radius: 240
            x: parent.width * 0.58
            y: parent.height * 0.42
            color: "#A855F7"
            opacity: NovaTheme.darkMode ? 0.15 : 0.18
        }
    }

    // Global Menu Bar
    NovaGlassSurface {
        id: menuBar
        anchors.top: parent.top
        anchors.left: parent.left
        anchors.right: parent.right
        height: NovaTheme.menuBarHeight
        cornerRadius: 0
        elevated: true
        z: 30

        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 12
            anchors.rightMargin: 14
            spacing: 4

            NovaMenuBarItem {
                text: "✦ Nova"
                emphasized: true
                onTriggered: shellController.toggleLaunchpad()
            }

            NovaMenuBarItem {
                text: shellController.activeAppTitle
                emphasized: true
                onTriggered: root.showWorkspaceWindow = true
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

            NovaMenuBarItem {
                text: NovaTheme.darkMode ? "Dark" : "Light"
                onTriggered: NovaTheme.toggleTheme()
            }

            NovaMenuBarItem {
                text: "Launchpad"
                active: shellController.launchpadOpen
                onTriggered: shellController.toggleLaunchpad()
            }

            Text {
                text: shellController.currentTimeText
                font.pixelSize: 12
                font.weight: Font.Medium
                color: NovaTheme.textPrimary
                Layout.leftMargin: 6
            }
        }
    }

    // Desktop Workspace Preview & Window Decoration Integration Plan
    NovaWindowFrame {
        id: workspaceWindow
        visible: root.showWorkspaceWindow
        width: Math.min(parent.width - 140, 780)
        height: Math.min(parent.height - 200, 440)
        anchors.centerIn: parent
        anchors.verticalCenterOffset: -24
        title: "Nova OS — Desktop Architecture & Window Decoration Plan"
        subtitle: "Prototype Shell · C++20 / Qt 6 / QML / Nova.DesignSystem"

        onCloseRequested: root.showWorkspaceWindow = false
        onMinimizeRequested: root.showWorkspaceWindow = false
        onZoomRequested: workspaceWindow.width = workspaceWindow.width > 800 ? 780 : Math.min(root.width - 80, 980)

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 22
            spacing: 14

            RowLayout {
                Layout.fillWidth: true
                spacing: 12

                NovaCard {
                    Layout.fillWidth: true
                    heading: "KWin & Window Decoration Integration"

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: "• Phase 2 (Current): Client-side NovaWindowFrame with unified toolbar & traffic-light controls.\n"
                            + "• Phase 3 (Planned): KWin Aurorae/C++ decoration bridge (nova-kwin-bridge), "
                            + "wlr-layer-shell-unstable-v1 panels, org_kde_kwin_appmenu global menu export, "
                            + "and dual-pass Kawase backdrop blur shader (nova-effect-glass)."
                        font.pixelSize: 12
                        lineHeight: 1.35
                        color: NovaTheme.textSecondary
                    }
                }

                NovaCard {
                    Layout.preferredWidth: 250
                    heading: "Theme & Surface Controls"

                    Text {
                        text: "Mode: " + (NovaTheme.darkMode ? "Dark Glass" : "Light Glass")
                        font.pixelSize: 12
                        color: NovaTheme.textSecondary
                    }

                    RowLayout {
                        spacing: 8
                        NovaButton {
                            text: NovaTheme.darkMode ? "Switch to Light" : "Switch to Dark"
                            primary: true
                            onClicked: NovaTheme.toggleTheme()
                        }
                    }

                    NovaButton {
                        text: "Open System Settings"
                        onClicked: shellController.activateApplication("nova-settings")
                    }
                }
            }

            NovaGlassSurface {
                Layout.fillWidth: true
                Layout.preferredHeight: 46
                cornerRadius: NovaTheme.cornerRadiusSmall

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: 14
                    text: shellController.statusBanner
                    font.pixelSize: 12
                    color: NovaTheme.textPrimary
                    elide: Text.ElideRight
                }
            }
        }
    }

    // Launchpad Overlay
    LaunchpadOverlay {
        anchors.fill: parent
        anchors.topMargin: NovaTheme.menuBarHeight
        z: 20
        launcherModel: shellController.launcherModel
        open: shellController.launchpadOpen
        onLaunchRequested: function(appId) {
            shellController.activateApplication(appId)
        }
        onCloseRequested: shellController.launchpadOpen = false
    }

    // Floating Dock
    FloatingDock {
        id: dock
        z: 25
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 14
        dockModel: shellController.dockModel
        onItemTriggered: function(appId) {
            if (appId === "nova-finder") {
                root.showWorkspaceWindow = true
            }
        }
    }
}
