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

    property int currentTab: 0
    property string navFilter: ""
    property string selectedFlatpakPerms: ""
    property var pendingConfirmAction: null
    readonly property bool compactLayout: width < 760

    function askConfirm(headingText, bodyText, actionLabel, callbackFn) {
        pendingConfirmAction = callbackFn
        globalConfirm.ask(headingText, bodyText, actionLabel, true)
    }

    readonly property var sidebarPages: [
        { title: "Appearance", glyph: "◐" },
        { title: "Displays", glyph: "▭" },
        { title: "Network & Wi-Fi", glyph: "◈" },
        { title: "Bluetooth", glyph: "ᛒ" },
        { title: "Sound", glyph: "♫" },
        { title: "Keyboard & Shortcuts", glyph: "⌨" },
        { title: "Mouse & Touchpad", glyph: "☉" },
        { title: "Notifications", glyph: "◬" },
        { title: "Power & Battery", glyph: "⚡" },
        { title: "Privacy & Permissions", glyph: "⊘" },
        { title: "Security & Firewall", glyph: "⛨" },
        { title: "Users & Accounts", glyph: "☺" },
        { title: "Storage", glyph: "▤" },
        { title: "System Information", glyph: "✦" },
        { title: "Updates & Recovery", glyph: "↻" }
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
                            Text {
                                Layout.fillWidth: true
                                text: "Appearance"
                                font.pixelSize: NovaTheme.scaled(13)
                                color: NovaTheme.textPrimary
                            }
                            NovaSegmentedControl {
                                model: ["Dark", "Light"]
                                currentIndex: NovaTheme.darkMode ? 0 : 1
                                onActivated: function(idx) {
                                    const dark = (idx === 0)
                                    NovaTheme.darkMode = dark
                                    novaPreferences.setValue("appearance/darkMode", dark)
                                    systemInfo.syncDarkModeToShell(dark)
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
                                        property bool selected: NovaTheme.accentColor.toString().toLowerCase() === modelData.toLowerCase()
                                        width: 22; height: 22; radius: 11
                                        color: modelData
                                        border.width: selected ? 2.5 : 1
                                        border.color: selected ? "#FFFFFF" : "#33FFFFFF"
                                        MouseArea {
                                            anchors.fill: parent
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: {
                                                NovaTheme.accentColor = modelData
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
                                Layout.fillWidth: true
                                from: 0.35; to: 0.96
                                value: NovaTheme.glassOpacity
                                onValueEdited: function(v) {
                                    NovaTheme.glassOpacity = v
                                    novaPreferences.setValue("appearance/glassOpacity", v)
                                    systemInfo.syncGlassOpacityToShell(v)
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
                                checked: NovaTheme.dockMagnification
                                onToggled: function(val) {
                                    NovaTheme.dockMagnification = val
                                    systemInfo.syncDockMagnificationToShell(val)
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text { Layout.fillWidth: true; text: "Reduced Motion & Shadow Effects"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                            NovaSwitch {
                                checked: NovaTheme.reducedMotion
                                onToggled: function(val) {
                                    NovaTheme.reducedMotion = val
                                    novaPreferences.setValue("appearance/reducedMotion", val)
                                    systemInfo.syncReducedMotionToShell(val)
                                }
                            }
                        }
                    }

                    // 1. Displays & Monitor Configuration
                    NovaCard {
                        visible: root.currentTab === 1
                        Layout.fillWidth: true
                        heading: "Displays & Scaling (" + systemInfo.displayModel.count + " detected)"

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            Text { text: "Interface Scale"; font.pixelSize: 13; color: NovaTheme.textPrimary }
                            NovaSlider {
                                Layout.fillWidth: true
                                from: 0.85; to: 1.40
                                value: NovaTheme.uiScale
                                onValueEdited: function(v) {
                                    const snapped = Math.round(v * 20) / 20
                                    NovaTheme.uiScale = snapped
                                    systemInfo.syncUiScaleToShell(snapped)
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
                        }

                        Repeater {
                            model: systemInfo.displayModel
                            delegate: NovaGlassSurface {
                                required property string displayName
                                required property string resolutionText
                                required property real refreshRateHz
                                required property bool primary
                                Layout.fillWidth: true
                                Layout.preferredHeight: 52
                                cornerRadius: NovaTheme.cornerRadiusSmall
                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.left: parent.left
                                    anchors.margins: 12
                                    Text {
                                        text: displayName + (primary ? " (Primary)" : "")
                                        font.pixelSize: 13; font.weight: Font.DemiBold; color: NovaTheme.textPrimary
                                    }
                                    Text {
                                        text: resolutionText + " · " + Math.round(refreshRateHz) + " Hz"
                                        font.pixelSize: 11; color: NovaTheme.textMuted
                                    }
                                }
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Note: Hardware DRM/KMS monitor layout rearrangement requires a KWin OutputManagement session."
                            font.pixelSize: 11; color: NovaTheme.textMuted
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
