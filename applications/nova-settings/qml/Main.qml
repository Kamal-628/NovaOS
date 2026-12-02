import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem
import Nova.AppKit

NovaAppWindow {
    id: root
    width: 960
    height: 640
    minimumWidth: 680
    minimumHeight: 460
    title: "Nova System Settings"
    frameTitle: "System Settings"
    frameSubtitle: sidebarPages[currentTab].title

    property int currentTab: (typeof settingsNavigator !== "undefined" && settingsNavigator)
                             ? settingsNavigator.requestedTab : 0
    property string navFilter: ""
    property string selectedFlatpakPerms: ""
    property var pendingConfirmAction: null
    property string appearanceSavedFeedback: ""
    readonly property bool compactLayout: width < 760

    Connections {
        target: (typeof settingsNavigator !== "undefined") ? settingsNavigator : null
        function onRequestedTabChanged() {
            if (settingsNavigator) {
                root.currentTab = settingsNavigator.requestedTab
                root.raise()
                root.requestActivate()
            }
        }
    }

    Timer {
        id: savedFeedbackTimer
        interval: 1800
        onTriggered: root.appearanceSavedFeedback = ""
    }

    Connections {
        target: novaThemeController
        function onPreferencesSaved(summary) {
            root.appearanceSavedFeedback = summary
            savedFeedbackTimer.restart()
        }
    }

    function askConfirm(headingText, bodyText, actionLabel, callbackFn) {
        pendingConfirmAction = callbackFn
        globalConfirm.ask(headingText, bodyText, actionLabel, true)
    }

    readonly property var sidebarPages: [
        { title: "Appearance", glyph: "◐", keywords: "theme accent glass dark light" },
        { title: "Displays", glyph: "▭", keywords: "monitor resolution scale edid hdmi" },
        { title: "Network & Wi-Fi", glyph: "◈", keywords: "wifi internet" },
        { title: "Bluetooth", glyph: "ᛒ", keywords: "devices audio" },
        { title: "Sound", glyph: "♫", keywords: "audio volume" },
        { title: "Keyboard & Shortcuts", glyph: "⌨", keywords: "input keys" },
        { title: "Mouse & Touchpad", glyph: "☉", keywords: "pointer scroll" },
        { title: "Notifications", glyph: "◬", keywords: "alerts dnd" },
        { title: "Power & Battery", glyph: "⚡", keywords: "charging profile energy" },
        { title: "Privacy & Permissions", glyph: "⊘", keywords: "portal flatpak" },
        { title: "Security & Firewall", glyph: "⛨", keywords: "selinux encryption" },
        { title: "Users & Accounts", glyph: "☺", keywords: "user profile" },
        { title: "Storage", glyph: "▤", keywords: "disks btrfs" },
        { title: "System Information", glyph: "✦", keywords: "about hardware os" },
        { title: "Updates & Recovery", glyph: "↻", keywords: "dnf5 snapshot" },
        { title: "Wallpaper", glyph: "◫", keywords: "background desktop image slideshow gradient color" }
    ]

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        NovaToolbar {
            Text {
                text: root.sidebarPages[root.currentTab].glyph + "  " + root.sidebarPages[root.currentTab].title
                font.family: NovaTheme.fontFamilySans
                font.pixelSize: NovaTheme.scaled(14)
                font.weight: Font.DemiBold
                color: NovaTheme.textPrimary
            }
            Item { Layout.fillWidth: true }
            Text {
                visible: systemBackend.lastActionMessage.length > 0
                text: systemBackend.lastActionMessage
                font.pixelSize: 11
                color: NovaTheme.textSecondary
                elide: Text.ElideRight
                Layout.maximumWidth: 360
            }
            NovaButton {
                text: "Refresh"
                onClicked: {
                    systemBackend.refreshAll()
                    polkitHelper.refreshStatus()
                    networkBackend.refreshAll()
                    bluetoothBackend.refreshAll()
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: NovaTheme.spacingM
            spacing: NovaTheme.spacingM

            // Searchable Sidebar
            NovaGlassSurface {
                Layout.preferredWidth: root.compactLayout ? 185 : 230
                Layout.fillHeight: true
                cornerRadius: NovaTheme.cornerRadiusMedium

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    NovaTextField {
                        Layout.fillWidth: true
                        placeholderText: "Filter settings..."
                        onTextChanged: root.navFilter = text.trim()
                    }

                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 3
                        model: root.sidebarPages

                        delegate: Rectangle {
                            required property var modelData
                            required property int index

                            readonly property bool matchesFilter: root.navFilter.length === 0
                                || modelData.title.toLowerCase().indexOf(root.navFilter.toLowerCase()) >= 0
                                || (modelData.keywords || "").toLowerCase().indexOf(root.navFilter.toLowerCase()) >= 0

                            visible: matchesFilter
                            width: ListView.view.width
                            height: matchesFilter ? NovaTheme.scaled(32) : 0
                            radius: NovaTheme.cornerRadiusSmall
                            color: root.currentTab === index
                                   ? NovaTheme.accentColor
                                   : (navMa.containsMouse ? NovaTheme.glassHighlight : "transparent")

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 8
                                spacing: 8

                                Text {
                                    text: modelData.glyph
                                    font.pixelSize: 12
                                    color: root.currentTab === index ? "#FFFFFF" : NovaTheme.textSecondary
                                }

                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.title
                                    font.family: NovaTheme.fontFamilySans
                                    font.pixelSize: NovaTheme.scaled(12)
                                    font.weight: root.currentTab === index ? Font.DemiBold : Font.Medium
                                    color: root.currentTab === index ? "#FFFFFF" : NovaTheme.textPrimary
                                    elide: Text.ElideRight
                                }
                            }

                            MouseArea {
                                id: navMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.currentTab = index
                            }
                        }
                    }
                }
            }

            // Content Pane
            Flickable {
                Layout.fillWidth: true
                Layout.fillHeight: true
                contentWidth: width
                contentHeight: contentColumn.implicitHeight + 12
                clip: true

                ColumnLayout {
                    id: contentColumn
                    width: parent.width
                    spacing: NovaTheme.spacingM

                    // 0. Appearance & Personalization
                    NovaCard {
                        visible: root.currentTab === 0
                        Layout.fillWidth: true
                        heading: "Theme & Accent"

                        RowLayout {
                            Layout.fillWidth: true
                            visible: root.appearanceSavedFeedback.length > 0
                            Text {
                                Layout.fillWidth: true
                                text: "✓ " + root.appearanceSavedFeedback
                                font.pixelSize: NovaTheme.scaled(11)
                                color: NovaTheme.accentColor
                                elide: Text.ElideRight
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: "Appearance"
                                font.pixelSize: NovaTheme.scaled(13)
                                color: NovaTheme.textPrimary
                            }
                            NovaSegmentedControl {
                                id: appearanceModeControl
                                objectName: "appearanceModeControl"
                                model: ["Dark", "Light"]
                                currentIndex: NovaTheme.darkMode ? 0 : 1
                                onActivated: function(idx) {
                                    const dark = (idx === 0)
                                    novaThemeController.setDarkMode(dark)
                                    systemInfo.syncDarkModeToShell(dark)
                                }
                                Connections {
                                    target: NovaTheme
                                    function onThemeChanged() {
                                        appearanceModeControl.currentIndex = NovaTheme.darkMode ? 0 : 1
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: "Accent Color"
                                font.pixelSize: NovaTheme.scaled(13)
                                color: NovaTheme.textPrimary
                            }
                            Row {
                                spacing: 8
                                Repeater {
                                    model: ["#0EA5E9", "#6366F1", "#A855F7", "#10B981", "#F59E0B", "#EF4444"]
                                    delegate: Rectangle {
                                        required property string modelData
                                        readonly property bool selected: NovaTheme.accentColor.toString().toLowerCase() === modelData.toLowerCase()
                                        objectName: "accentSwatch_" + modelData.toUpperCase()
                                        width: 22; height: 22; radius: 11
                                        color: modelData
                                        border.width: selected ? 2.5 : 1
                                        border.color: selected ? "#FFFFFF" : "#33FFFFFF"
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                novaThemeController.setAccentColor(modelData)
                                                systemInfo.syncAccentColorToShell(modelData)
                                            }
                                        }
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            Text { text: "Glass Opacity"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                            NovaSlider {
                                id: glassOpacitySlider
                                objectName: "glassOpacitySlider"
                                Layout.fillWidth: true
                                from: 0.35; to: 0.96
                                value: NovaTheme.glassOpacity
                                onValueEdited: function(v) {
                                    novaThemeController.setGlassOpacity(v)
                                    systemInfo.syncGlassOpacityToShell(v)
                                }
                                Connections {
                                    target: NovaTheme
                                    function onThemeChanged() {
                                        glassOpacitySlider.value = NovaTheme.glassOpacity
                                    }
                                }
                            }
                            Text {
                                Layout.preferredWidth: 42
                                horizontalAlignment: Text.AlignRight
                                text: Math.round(NovaTheme.glassOpacity * 100) + "%"
                                font.family: NovaTheme.fontFamilyMono
                                font.pixelSize: 12
                                color: NovaTheme.textSecondary
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text { Layout.fillWidth: true; text: "Dock Magnification"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                            NovaSwitch {
                                id: dockMagnificationSwitch
                                objectName: "dockMagnificationSwitch"
                                checked: NovaTheme.dockMagnification
                                onToggled: function(val) {
                                    novaThemeController.setDockMagnification(val)
                                    systemInfo.syncDockMagnificationToShell(val)
                                }
                                Connections {
                                    target: NovaTheme
                                    function onThemeChanged() {
                                        dockMagnificationSwitch.checked = NovaTheme.dockMagnification
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text { Layout.fillWidth: true; text: "Reduced Motion & Shadow Effects"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                            NovaSwitch {
                                id: reducedMotionSwitch
                                objectName: "reducedMotionSwitch"
                                checked: NovaTheme.reducedMotion
                                onToggled: function(val) {
                                    novaThemeController.setReducedMotion(val)
                                    systemInfo.syncReducedMotionToShell(val)
                                }
                                Connections {
                                    target: NovaTheme
                                    function onThemeChanged() {
                                        reducedMotionSwitch.checked = NovaTheme.reducedMotion
                                    }
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: "Desktop Wallpaper"
                                font.pixelSize: 13
                                color: NovaTheme.textPrimary
                            }
                            NovaButton {
                                text: "Customize Wallpaper..."
                                onClicked: root.currentTab = 15
                            }
                        }
                    }

                    // 1. Displays & Monitor Configuration
                    NovaCard {
                        visible: root.currentTab === 1
                        Layout.fillWidth: true
                        heading: "Displays & Scaling (" + systemInfo.displayModel.activeCount + " active · "
                                 + systemInfo.displayModel.count + " detected)"

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            Text { text: "Interface Scale"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                            NovaSlider {
                                id: uiScaleSlider
                                objectName: "uiScaleSlider"
                                Layout.fillWidth: true
                                from: 0.85; to: 1.40
                                value: NovaTheme.uiScale
                                onValueEdited: function(v) {
                                    const snapped = Math.round(v * 20) / 20
                                    novaThemeController.setUiScale(snapped)
                                    systemInfo.syncUiScaleToShell(snapped)
                                }
                                Connections {
                                    target: NovaTheme
                                    function onThemeChanged() {
                                        uiScaleSlider.value = NovaTheme.uiScale
                                    }
                                }
                            }
                            Text {
                                Layout.preferredWidth: 46
                                horizontalAlignment: Text.AlignRight
                                text: NovaTheme.uiScale.toFixed(2) + "×"
                                font.family: NovaTheme.fontFamilyMono
                                font.pixelSize: 12
                                color: NovaTheme.textSecondary
                            }
                            NovaButton {
                                text: "Detect"
                                implicitHeight: 28
                                onClicked: systemInfo.displayModel.refresh()
                            }
                        }

                        // Safe confirmation countdown banner (when backend applies layout/mode changes)
                        NovaGlassSurface {
                            visible: systemInfo.displayModel.pendingConfirmation
                            Layout.fillWidth: true
                            Layout.preferredHeight: 54
                            elevated: true
                            cornerRadius: NovaTheme.cornerRadiusSmall
                            border.width: 1
                            border.color: NovaTheme.accentColor

                            RowLayout {
                                anchors.fill: parent
                                anchors.margins: 10
                                spacing: 10
                                Text {
                                    Layout.fillWidth: true
                                    text: systemInfo.displayModel.lastStatusMessage + " (auto-revert in "
                                          + systemInfo.displayModel.confirmationSecondsLeft + "s)"
                                    font.pixelSize: 12
                                    font.weight: Font.Medium
                                    color: NovaTheme.textPrimary
                                    elide: Text.ElideRight
                                }
                                NovaButton {
                                    text: "Keep Changes"
                                    primary: true
                                    implicitHeight: 28
                                    onClicked: systemInfo.displayModel.confirmPendingChange()
                                }
                                NovaButton {
                                    text: "Revert"
                                    implicitHeight: 28
                                    onClicked: systemInfo.displayModel.revertPendingChange()
                                }
                            }
                        }

                        Text {
                            visible: systemInfo.displayModel.lastError.length > 0
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: systemInfo.displayModel.lastError
                            font.pixelSize: 12
                            color: NovaTheme.dangerColor
                        }

                        Repeater {
                            model: systemInfo.displayModel
                            delegate: NovaGlassSurface {
                                required property string displayName
                                required property string modelName
                                required property string manufacturer
                                required property string connectorType
                                required property bool connected
                                required property bool enabled
                                required property string resolutionText
                                required property real scaleFactor
                                required property real refreshRateHz
                                required property int orientation
                                required property string positionText
                                required property var availableModes
                                required property bool primary
                                required property string dataSource

                                Layout.fillWidth: true
                                Layout.preferredHeight: displayCol.implicitHeight + 22
                                cornerRadius: NovaTheme.cornerRadiusSmall

                                ColumnLayout {
                                    id: displayCol
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.top: parent.top
                                    anchors.margins: 12
                                    spacing: 6

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            Layout.fillWidth: true
                                            text: (modelName.length > 0 ? (modelName + " — ") : "")
                                                  + displayName + (primary ? " (Primary)" : "")
                                            font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                            color: NovaTheme.textPrimary
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            text: !connected ? "Disconnected"
                                                : (enabled ? "Active" : "Connected · Disabled")
                                            font.pixelSize: 11
                                            font.weight: Font.Medium
                                            color: enabled ? NovaTheme.accentColor : NovaTheme.textMuted
                                        }
                                    }

                                    GridLayout {
                                        Layout.fillWidth: true
                                        columns: 2
                                        columnSpacing: 16
                                        rowSpacing: 3

                                        Text { text: "Connector & Type"; font.pixelSize: 11; color: NovaTheme.textMuted }
                                        Text { text: displayName + " (" + connectorType + ")"; font.pixelSize: 11; color: NovaTheme.textSecondary }

                                        Text { text: "Mode & Refresh"; font.pixelSize: 11; color: NovaTheme.textMuted }
                                        Text { text: resolutionText + " · " + Math.round(refreshRateHz) + " Hz"; font.pixelSize: 11; color: NovaTheme.textPrimary }

                                        Text { text: "Layout & Rotation"; font.pixelSize: 11; color: NovaTheme.textMuted }
                                        Text { text: "Pos " + positionText + " · " + orientation + "°"; font.pixelSize: 11; color: NovaTheme.textSecondary }

                                        Text { text: "Available Modes"; font.pixelSize: 11; color: NovaTheme.textMuted }
                                        Text {
                                            Layout.fillWidth: true
                                            text: availableModes.length > 0 ? availableModes.slice(0, 6).join(", ") : "Reported by compositor"
                                            font.pixelSize: 11
                                            color: NovaTheme.textSecondary
                                            elide: Text.ElideRight
                                        }

                                        Text { text: "Source"; font.pixelSize: 11; color: NovaTheme.textMuted }
                                        Text { text: dataSource; font.pixelSize: 11; color: NovaTheme.textMuted }
                                    }

                                    // Interactive controls shown ONLY when compositor output backend supports mutation
                                    Flow {
                                        visible: systemInfo.displayModel.canApplyConfiguration
                                        Layout.fillWidth: true
                                        spacing: 6

                                        NovaButton {
                                            visible: enabled && !primary
                                            text: "Set Primary"
                                            implicitHeight: 26
                                            onClicked: systemInfo.displayModel.requestSetPrimary(displayName)
                                        }
                                        NovaButton {
                                            visible: connected
                                            text: enabled ? "Disable Output" : "Enable Output"
                                            implicitHeight: 26
                                            onClicked: systemInfo.displayModel.requestSetEnabled(displayName, !enabled)
                                        }
                                        NovaButton {
                                            visible: enabled
                                            text: "Rotate +90°"
                                            implicitHeight: 26
                                            onClicked: systemInfo.displayModel.requestOrientationChange(displayName, (orientation + 90) % 360)
                                        }
                                        NovaButton {
                                            visible: enabled && systemInfo.displayModel.count > 1 && !primary
                                            text: "Place Right"
                                            implicitHeight: 26
                                            onClicked: systemInfo.displayModel.requestArrangement(
                                                           displayName, "right-of",
                                                           systemInfo.displayModel.primaryOutputName)
                                        }
                                    }
                                }
                            }
                        }

                        Text {
                            visible: !systemInfo.displayModel.canApplyConfiguration
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: systemInfo.displayModel.applyCapabilityReason
                            font.pixelSize: 11
                            color: NovaTheme.textMuted
                        }
                    }

                    // 2. Network & Wi-Fi
                    WifiSettingsPage {
                        visible: root.currentTab === 2
                        onConfirmRequested: function(h, b, lbl, cb) { root.askConfirm(h, b, lbl, cb) }
                    }

                    // 3. Bluetooth
                    BluetoothSettingsPage {
                        visible: root.currentTab === 3
                        onConfirmRequested: function(h, b, lbl, cb) { root.askConfirm(h, b, lbl, cb) }
                    }

                    // 4. Sound & Audio Devices
                    NovaCard {
                        visible: root.currentTab === 4
                        Layout.fillWidth: true
                        heading: "Sound & Audio Devices"

                        Text { text: systemBackend.audioSummary; font.pixelSize: 13; color: NovaTheme.textPrimary }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            Text { text: "Output Volume"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                            NovaSlider {
                                Layout.fillWidth: true
                                enabledState: systemBackend.audioAvailable
                                from: 0; to: 100
                                value: systemBackend.audioVolumePercent
                                onValueEdited: function(v) { systemBackend.setAudioVolume(Math.round(v)) }
                            }
                            Text {
                                Layout.preferredWidth: 42
                                horizontalAlignment: Text.AlignRight
                                text: systemBackend.audioVolumePercent + "%"
                                font.family: NovaTheme.fontFamilyMono
                                font.pixelSize: 12
                                color: NovaTheme.textSecondary
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text { Layout.fillWidth: true; text: "Mute Default Output"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                            NovaSwitch {
                                enabledState: systemBackend.audioAvailable
                                checked: systemBackend.audioMuted
                                onToggled: function() { systemBackend.toggleAudioMute() }
                            }
                        }

                        Text {
                            visible: systemBackend.audioSinks.length > 0
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Detected Sinks:\n" + systemBackend.audioSinks.join("\n")
                            font.family: NovaTheme.fontFamilyMono
                            font.pixelSize: 11
                            color: NovaTheme.textSecondary
                        }
                    }

                    // 5. Keyboard & Shortcuts
                    NovaCard {
                        visible: root.currentTab === 5
                        Layout.fillWidth: true
                        heading: "Keyboard & Nova Shell Shortcuts"

                        Text { text: "Active XKB Layout: " + systemBackend.keyboardLayout; font.pixelSize: 13; color: NovaTheme.textPrimary }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "• Ctrl+Space / Alt+Space — Toggle Launchpad\n"
                                + "• F3 / Ctrl+Up — Toggle Mission Control\n"
                                + "• Ctrl+Left / Ctrl+Right — Switch Virtual Space\n"
                                + "• Alt+Tab / Ctrl+Tab — Switch Open Applications\n"
                                + "• Ctrl+Alt+Left / Right / Return — Tile Window\n"
                                + "• F11 — Toggle Fullscreen\n"
                                + "• Ctrl+Q — Close Active Window"
                            font.family: NovaTheme.fontFamilyMono
                            font.pixelSize: 11
                            lineHeight: 1.4
                            color: NovaTheme.textSecondary
                        }
                    }

                    // 6. Mouse & Touchpad
                    NovaCard {
                        visible: root.currentTab === 6
                        Layout.fillWidth: true
                        heading: "Mouse & Touchpad"

                        RowLayout {
                            Layout.fillWidth: true
                            Text { Layout.fillWidth: true; text: "Natural Scrolling (Nova Session Preference)"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                            NovaSwitch {
                                checked: novaPreferences.value("input/naturalScroll", true)
                                onToggled: function(val) { novaPreferences.setValue("input/naturalScroll", val) }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Detected Input Devices (/proc/bus/input/devices):\n" + systemBackend.inputDevices.slice(0, 10).join("\n")
                            font.family: NovaTheme.fontFamilyMono
                            font.pixelSize: 11
                            color: NovaTheme.textSecondary
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Note: Live libinput touchpad gesture tuning applies under KWin (Phase 3)."
                            font.pixelSize: 11; color: NovaTheme.textMuted
                        }
                    }

                    // 7. Notifications
                    NovaCard {
                        visible: root.currentTab === 7
                        Layout.fillWidth: true
                        heading: "Notifications"

                        Text {
                            text: novaNotifications.dbusConnected
                                  ? "Desktop Notification Daemon: org.freedesktop.Notifications connected"
                                  : "Desktop Notification Daemon: D-Bus service unavailable in this session"
                            font.pixelSize: 12; color: NovaTheme.textSecondary
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text { Layout.fillWidth: true; text: "Do Not Disturb"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                            NovaSwitch {
                                checked: novaPreferences.value("notifications/dnd", false)
                                onToggled: function(val) { novaPreferences.setValue("notifications/dnd", val) }
                            }
                        }

                        NovaButton {
                            text: "Send Test Notification"
                            primary: true
                            onClicked: novaNotifications.sendNotification(
                                "Nova OS Notification Test",
                                "Delivered via org.freedesktop.Notifications from Nova Settings."
                            )
                        }
                    }

                    // 8. Power & Battery
                    NovaCard {
                        visible: root.currentTab === 8
                        Layout.fillWidth: true
                        heading: "Power & Battery"

                        Text { text: systemBackend.powerSummary; font.pixelSize: 13; color: NovaTheme.textPrimary }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text { Layout.fillWidth: true; text: "Power Profile"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                            NovaSegmentedControl {
                                model: ["power-saver", "balanced", "performance"]
                                currentIndex: Math.max(0, ["power-saver", "balanced", "performance"].indexOf(systemBackend.powerProfile))
                                onActivated: function(idx) {
                                    systemBackend.setPowerProfile(["power-saver", "balanced", "performance"][idx])
                                }
                            }
                        }

                        Text {
                            visible: !systemBackend.powerProfilesAvailable
                            text: "Note: net.hadess.PowerProfiles D-Bus daemon is unavailable in this environment."
                            font.pixelSize: 11; color: NovaTheme.textMuted
                        }
                    }

                    // 9. Privacy & Permissions
                    NovaCard {
                        visible: root.currentTab === 9
                        Layout.fillWidth: true
                        heading: "Privacy & Sandboxed App Permissions"

                        Text { text: systemBackend.portalStatus; font.pixelSize: 13; color: NovaTheme.textPrimary }

                        Text {
                            visible: systemBackend.flatpakApps.length === 0
                            text: "No Flatpak applications installed or accessible."
                            font.pixelSize: 12; color: NovaTheme.textMuted
                        }

                        Repeater {
                            model: systemBackend.flatpakApps.slice(0, 10)
                            delegate: RowLayout {
                                required property string modelData
                                Layout.fillWidth: true
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData
                                    font.family: NovaTheme.fontFamilyMono
                                    font.pixelSize: 11
                                    color: NovaTheme.textSecondary
                                }
                                NovaButton {
                                    text: "Inspect"
                                    implicitHeight: 26
                                    onClicked: {
                                        const appId = modelData.split(/\s+/)[0]
                                        root.selectedFlatpakPerms = systemBackend.inspectFlatpakPermissions(appId)
                                    }
                                }
                            }
                        }

                        Text {
                            visible: root.selectedFlatpakPerms.length > 0
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: root.selectedFlatpakPerms
                            font.family: NovaTheme.fontFamilyMono
                            font.pixelSize: 11
                            color: NovaTheme.textPrimary
                        }
                    }

                    // 10. Security & Firewall Status
                    NovaCard {
                        visible: root.currentTab === 10
                        Layout.fillWidth: true
                        heading: "Security & Firewall Status (Read-Only Inspection)"

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 16
                            rowSpacing: 8

                            Text { text: "SELinux Mode"; font.pixelSize: 12; color: NovaTheme.textMuted }
                            Text { text: systemBackend.selinuxStatus; font.pixelSize: 13; color: NovaTheme.textPrimary }

                            Text { text: "Firewall (firewalld)"; font.pixelSize: 12; color: NovaTheme.textMuted }
                            Text { text: systemBackend.firewallStatus; font.pixelSize: 13; color: NovaTheme.textPrimary }

                            Text { text: "Disk Encryption"; font.pixelSize: 12; color: NovaTheme.textMuted }
                            Text { text: systemBackend.encryptionSummary; font.pixelSize: 13; color: NovaTheme.textPrimary }
                        }
                    }

                    // 11. Users & Accounts
                    NovaCard {
                        visible: root.currentTab === 11
                        Layout.fillWidth: true
                        heading: "Users & Accounts"

                        Text { text: "Current User: " + systemBackend.currentUserName; font.pixelSize: 14; font.weight: Font.DemiBold; color: NovaTheme.textPrimary }
                        Text { text: systemBackend.currentUserDetails; font.family: NovaTheme.fontFamilyMono; font.pixelSize: 11; color: NovaTheme.textSecondary }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Local Accounts (UID >= 1000):\n" + systemBackend.localAccounts.join("\n")
                            font.family: NovaTheme.fontFamilyMono
                            font.pixelSize: 11
                            color: NovaTheme.textSecondary
                        }
                    }

                    // 12. Storage
                    NovaCard {
                        visible: root.currentTab === 12
                        Layout.fillWidth: true
                        heading: "Mounted Storage Volumes"

                        Repeater {
                            model: systemBackend.mountedVolumes
                            delegate: NovaGlassSurface {
                                required property var modelData
                                Layout.fillWidth: true
                                Layout.preferredHeight: 62
                                cornerRadius: NovaTheme.cornerRadiusSmall

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            Layout.fillWidth: true
                                            text: modelData.rootPath + "  (" + modelData.device + " · " + modelData.fsType + ")"
                                            font.pixelSize: 12; font.weight: Font.DemiBold; color: NovaTheme.textPrimary
                                            elide: Text.ElideRight
                                        }
                                        Text {
                                            text: modelData.sizeText
                                            font.family: NovaTheme.fontFamilyMono
                                            font.pixelSize: 11; color: NovaTheme.textSecondary
                                        }
                                    }

                                    Rectangle {
                                        Layout.fillWidth: true
                                        height: 5; radius: 2.5
                                        color: NovaTheme.glassBorder
                                        Rectangle {
                                            height: parent.height; radius: parent.radius
                                            width: parent.width * Math.max(0.02, Math.min(1.0, modelData.usedRatio))
                                            color: NovaTheme.accentColor
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // 13. System Information
                    NovaCard {
                        visible: root.currentTab === 13
                        Layout.fillWidth: true
                        heading: "System & Hardware Information"

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 14
                            Image {
                                width: 48; height: 48
                                source: "qrc:/nova/branding/icons/nova-logo.svg"
                                sourceSize.width: 96; sourceSize.height: 96
                                smooth: true; mipmap: true
                            }
                            Column {
                                Layout.fillWidth: true
                                Text { text: "Nova OS Desktop"; font.pixelSize: 15; font.weight: Font.Bold; color: NovaTheme.textPrimary }
                                Text { text: systemBackend.cpuModel + " · " + systemBackend.memorySummary; font.pixelSize: 12; color: NovaTheme.textSecondary }
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 16
                            rowSpacing: 6

                            Text { text: "Base OS"; font.pixelSize: 12; color: NovaTheme.textMuted }
                            Text { text: systemInfo.osPrettyName; font.pixelSize: 13; color: NovaTheme.textPrimary }

                            Text { text: "Kernel"; font.pixelSize: 12; color: NovaTheme.textMuted }
                            Text { text: systemInfo.kernelVersion; font.pixelSize: 13; color: NovaTheme.textPrimary }

                            Text { text: "Architecture"; font.pixelSize: 12; color: NovaTheme.textMuted }
                            Text { text: systemInfo.architecture; font.pixelSize: 13; color: NovaTheme.textPrimary }

                            Text { text: "Hostname"; font.pixelSize: 12; color: NovaTheme.textMuted }
                            Text { text: systemInfo.hostName; font.pixelSize: 13; color: NovaTheme.textPrimary }

                            Text { text: "Qt Runtime"; font.pixelSize: 12; color: NovaTheme.textMuted }
                            Text { text: systemInfo.qtVersion; font.pixelSize: 13; color: NovaTheme.textPrimary }

                            Text { text: "Wayland Display"; font.pixelSize: 12; color: NovaTheme.textMuted }
                            Text { text: systemInfo.waylandDisplay; font.pixelSize: 13; color: NovaTheme.textPrimary }
                        }
                    }

                    // 14. Updates & Recovery
                    NovaCard {
                        visible: root.currentTab === 14
                        Layout.fillWidth: true
                        heading: "System Updates & Snapshot Recovery"

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: systemBackend.updateSummary
                            font.pixelSize: 13
                            color: NovaTheme.textPrimary
                        }

                        NovaButton {
                            text: "Check Cached DNF5 Updates"
                            primary: true
                            onClicked: systemBackend.checkCachedUpdates()
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Note: Offline transaction staging and Btrfs BLS snapshot rollback are handled by nova-updated (Phase 5/7)."
                            font.pixelSize: 11; color: NovaTheme.textMuted
                        }
                    }

                    // 15. Wallpaper & Desktop Background
                    WallpaperSettingsPage {
                        visible: root.currentTab === 15
                        Layout.fillWidth: true
                        compactLayout: root.compactLayout
                    }
                }
            }
        }
    }

    NovaConfirmDialog {
        id: globalConfirm
        onConfirmed: {
            if (root.pendingConfirmAction) {
                root.pendingConfirmAction()
                root.pendingConfirmAction = null
            }
        }
        onCancelled: root.pendingConfirmAction = null
    }
}
