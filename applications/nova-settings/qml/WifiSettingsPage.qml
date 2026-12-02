import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Nova.DesignSystem
import Nova.AppKit

ColumnLayout {
    id: root
    Layout.fillWidth: true
    spacing: 12

    property bool showDetails: false
    property bool passwordSheetOpen: false
    property bool showPassword: false
    property string targetSsid: ""
    property string targetApPath: ""
    property string targetConnPath: ""
    property string targetSecurity: "WPA2"

    property bool hiddenSheetOpen: false
    property string hiddenSecurity: "WPA2/WPA3"
    property bool showHiddenPassword: false

    signal confirmRequested(string heading, string body, string confirmLabel, var callback)

    function signalGlyph(strength) {
        if (strength >= 75) return "▂▄▆█"
        if (strength >= 50) return "▂▄▆_"
        if (strength >= 25) return "▂▄__"
        return "▂___"
    }

    function openConnectFlow(net) {
        if (!net.secured || net.saved) {
            networkBackend.connectToNetwork(net.ssid, net.apPath, net.connectionPath, net.security, "")
        } else {
            root.targetSsid = net.ssid
            root.targetApPath = net.apPath
            root.targetConnPath = net.connectionPath
            root.targetSecurity = net.security
            root.showPassword = false
            passwordField.text = ""
            root.passwordSheetOpen = true
            passwordField.forceActiveFocus()
        }
    }

    // Header & Primary Radio Card
    NovaCard {
        Layout.fillWidth: true
        heading: "Wi-Fi & Network"

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Column {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: "Wi-Fi"
                    font.pixelSize: 15; font.weight: Font.Bold; color: NovaTheme.textPrimary
                }
                Text {
                    text: networkBackend.serviceStatus
                    font.pixelSize: 12; color: NovaTheme.textSecondary
                }
            }

            NovaSwitch {
                enabledState: networkBackend.available && networkBackend.hardwareWifiEnabled
                checked: networkBackend.wifiEnabled
                onToggled: function(val) { networkBackend.setWifiEnabled(val) }
            }
        }

        // Multiple Wi-Fi Adapter Switcher
        RowLayout {
            visible: networkBackend.wifiDevices.length > 1
            Layout.fillWidth: true
            spacing: 8
            Text { text: "Interface:"; font.pixelSize: 12; color: NovaTheme.textSecondary }
            Repeater {
                model: networkBackend.wifiDevices
                delegate: NovaButton {
                    required property var modelData
                    text: modelData.interfaceName
                    primary: modelData.objectPath === networkBackend.selectedWifiDevicePath
                    onClicked: networkBackend.selectWifiDevice(modelData.objectPath)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            NovaButton {
                text: networkBackend.scanning ? "Scanning..." : "Scan Networks"
                enabled: networkBackend.available && networkBackend.wifiEnabled && !networkBackend.scanning
                onClicked: networkBackend.requestScan()
            }

            NovaButton {
                text: "Other Network..."
                enabled: networkBackend.available && networkBackend.wifiEnabled
                onClicked: {
                    hiddenSsidField.text = ""
                    hiddenPassField.text = ""
                    root.hiddenSecurity = "WPA2/WPA3"
                    root.showHiddenPassword = false
                    root.hiddenSheetOpen = true
                    hiddenSsidField.forceActiveFocus()
                }
            }

            NovaButton {
                text: "Refresh"
                onClicked: networkBackend.refreshAll()
            }

            Item { Layout.fillWidth: true }

            Text {
                visible: networkBackend.connecting
                text: "Connecting..."
                font.pixelSize: 12; font.weight: Font.DemiBold; color: NovaTheme.accentColor
            }
        }

        // Error or Action Feedback Banner
        Rectangle {
            visible: networkBackend.lastError.length > 0 || networkBackend.actionStatus.length > 0
            Layout.fillWidth: true
            implicitHeight: feedbackTxt.implicitHeight + 14
            radius: 7
            color: networkBackend.lastError.length > 0 ? "#28EF4444" : "#220EA5E9"
            border.width: 1
            border.color: networkBackend.lastError.length > 0 ? "#EF4444" : NovaTheme.accentColor

            Text {
                id: feedbackTxt
                anchors.fill: parent
                anchors.margins: 7
                wrapMode: Text.WordWrap
                text: networkBackend.lastError.length > 0 ? networkBackend.lastError : networkBackend.actionStatus
                font.pixelSize: 12
                color: NovaTheme.textPrimary
            }
        }

        Text {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: polkitHelper.statusSummary
                  + (networkBackend.secretAgentRegistered ? " · Secret Agent registered" : "")
            font.pixelSize: 11; color: NovaTheme.textMuted
        }
    }

    // Active Connection Card + Technical Details
    NovaCard {
        visible: networkBackend.currentConnection.active === true
        Layout.fillWidth: true
        heading: "Current Network"

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Column {
                Layout.fillWidth: true
                spacing: 3
                Text {
                    text: "✓ " + (networkBackend.currentConnection.ssid || "")
                    font.pixelSize: 15; font.weight: Font.Bold; color: NovaTheme.textPrimary
                }
                Text {
                    text: (networkBackend.currentConnection.band || "")
                          + " · " + (networkBackend.currentConnection.security || "Open")
                          + " · Signal " + (networkBackend.currentConnection.signal || 0) + "%"
                    font.pixelSize: 12; color: NovaTheme.textSecondary
                }
            }

            NovaButton {
                text: root.showDetails ? "Hide Details" : "Details..."
                onClicked: root.showDetails = !root.showDetails
            }

            NovaButton {
                text: "Disconnect"
                onClicked: networkBackend.disconnectCurrent()
            }
        }

        GridLayout {
            visible: root.showDetails
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 16
            rowSpacing: 5

            Text { text: "Interface"; font.pixelSize: 12; color: NovaTheme.textMuted }
            Text { text: networkBackend.currentConnection.interfaceName || ""; font.family: NovaTheme.fontFamilyMono; font.pixelSize: 12; color: NovaTheme.textPrimary }

            Text { text: "IPv4 Address"; font.pixelSize: 12; color: NovaTheme.textMuted }
            Text { text: networkBackend.currentConnection.ipv4 || ""; font.family: NovaTheme.fontFamilyMono; font.pixelSize: 12; color: NovaTheme.textPrimary }

            Text { text: "IPv6 Address"; font.pixelSize: 12; color: NovaTheme.textMuted }
            Text { text: networkBackend.currentConnection.ipv6 || ""; font.family: NovaTheme.fontFamilyMono; font.pixelSize: 12; color: NovaTheme.textPrimary; elide: Text.ElideRight; Layout.fillWidth: true }

            Text { text: "Gateway"; font.pixelSize: 12; color: NovaTheme.textMuted }
            Text { text: networkBackend.currentConnection.gateway || ""; font.family: NovaTheme.fontFamilyMono; font.pixelSize: 12; color: NovaTheme.textPrimary }

            Text { text: "DNS Servers"; font.pixelSize: 12; color: NovaTheme.textMuted }
            Text { text: networkBackend.currentConnection.dns || ""; font.family: NovaTheme.fontFamilyMono; font.pixelSize: 12; color: NovaTheme.textPrimary; wrapMode: Text.WordWrap; Layout.fillWidth: true }

            Text { text: "Link Speed"; font.pixelSize: 12; color: NovaTheme.textMuted }
            Text { text: networkBackend.currentConnection.speedText || "Unknown"; font.family: NovaTheme.fontFamilyMono; font.pixelSize: 12; color: NovaTheme.textPrimary }
        }
    }

    // Available Wi-Fi Networks
    NovaCard {
        Layout.fillWidth: true
        heading: "Nearby & Available Networks (" + networkBackend.networks.length + ")"

        Text {
            visible: networkBackend.networks.length === 0
            text: !networkBackend.available
                  ? "NetworkManager D-Bus service unavailable."
                  : (!networkBackend.wifiEnabled
                         ? "Turn Wi-Fi on to view nearby access points."
                         : "No Wi-Fi access points reported. Try Scan Networks.")
            font.pixelSize: 12; color: NovaTheme.textMuted
        }

        Repeater {
            model: networkBackend.networks
            delegate: NovaGlassSurface {
                required property var modelData
                Layout.fillWidth: true
                Layout.preferredHeight: 54
                cornerRadius: NovaTheme.cornerRadiusSmall

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 10

                    Text {
                        text: root.signalGlyph(modelData.signal)
                        font.family: NovaTheme.fontFamilyMono
                        font.pixelSize: 12
                        color: modelData.connected ? NovaTheme.accentColor : NovaTheme.textSecondary
                    }

                    Column {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: modelData.ssid
                                  + (modelData.secured ? "  🔒" : "")
                                  + (modelData.connected ? "  · Connected" : (modelData.saved ? "  · Saved" : ""))
                            font.pixelSize: 13
                            font.weight: modelData.connected ? Font.Bold : Font.DemiBold
                            color: NovaTheme.textPrimary
                            elide: Text.ElideRight
                        }
                        Text {
                            text: modelData.security
                                  + (modelData.band.length > 0 ? " · " + modelData.band : "")
                                  + " · " + modelData.signal + "%"
                            font.pixelSize: 11; color: NovaTheme.textMuted
                        }
                    }

                    NovaButton {
                        visible: modelData.connected
                        text: "Disconnect"
                        onClicked: networkBackend.disconnectCurrent()
                    }

                    NovaButton {
                        visible: !modelData.connected
                        text: networkBackend.currentConnection.active ? "Switch" : "Connect"
                        primary: modelData.saved
                        onClicked: root.openConnectFlow(modelData)
                    }
                }
            }
        }
    }

    // Saved Network Profiles
    NovaCard {
        visible: networkBackend.savedConnections.length > 0
        Layout.fillWidth: true
        heading: "Saved Wi-Fi Networks (" + networkBackend.savedConnections.length + ")"

        Repeater {
            model: networkBackend.savedConnections
            delegate: NovaGlassSurface {
                required property var modelData
                Layout.fillWidth: true
                Layout.preferredHeight: 56
                cornerRadius: NovaTheme.cornerRadiusSmall

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 12
                    spacing: 10

                    Column {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: modelData.id + (modelData.ssid.length > 0 && modelData.ssid !== modelData.id ? " (" + modelData.ssid + ")" : "")
                            font.pixelSize: 13; font.weight: Font.DemiBold; color: NovaTheme.textPrimary
                            elide: Text.ElideRight
                        }
                        Text {
                            text: "Security: " + modelData.security
                            font.pixelSize: 11; color: NovaTheme.textMuted
                        }
                    }

                    Text { text: "Auto-Join"; font.pixelSize: 11; color: NovaTheme.textSecondary }
                    NovaSwitch {
                        checked: modelData.autoConnect
                        onToggled: function(val) { networkBackend.setAutoConnect(modelData.connectionPath, val) }
                    }

                    NovaButton {
                        text: "Connect"
                        onClicked: networkBackend.reconnectConnection(modelData.connectionPath)
                    }

                    NovaButton {
                        text: "Forget"
                        onClicked: {
                            const pathToForget = modelData.connectionPath
                            root.confirmRequested("Forget Wi-Fi Network?",
                                                  "Remove saved profile \"" + modelData.id + "\"? Credentials managed by NetworkManager will be deleted.",
                                                  "Forget",
                                                  function() { networkBackend.forgetConnection(pathToForget) })
                        }
                    }
                }
            }
        }
    }

    // Other / Wired Interfaces
    NovaCard {
        visible: networkBackend.otherDevices.length > 0
        Layout.fillWidth: true
        heading: "Other Network Interfaces"

        Repeater {
            model: networkBackend.otherDevices
            delegate: RowLayout {
                required property var modelData
                Layout.fillWidth: true
                Text {
                    Layout.fillWidth: true
                    text: modelData.interfaceName + " (" + modelData.deviceType + ")"
                    font.pixelSize: 12; color: NovaTheme.textPrimary
                }
                Text {
                    text: modelData.stateLabel
                    font.pixelSize: 12; color: NovaTheme.textSecondary
                }
            }
        }
    }

    // Password Dialog Sheet
    NovaGlassSurface {
        visible: root.passwordSheetOpen
        Layout.fillWidth: true
        Layout.preferredHeight: 168
        elevated: true
        cornerRadius: NovaTheme.cornerRadiusMedium

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            Text {
                text: "Join \"" + root.targetSsid + "\" (" + root.targetSecurity + ")"
                font.pixelSize: 14; font.weight: Font.Bold; color: NovaTheme.textPrimary
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8
                NovaTextField {
                    id: passwordField
                    Layout.fillWidth: true
                    placeholderText: "Wi-Fi Password"
                    echoMode: root.showPassword ? TextInput.Normal : TextInput.Password
                    Keys.onReturnPressed: connectPwdBtn.clicked()
                }
                NovaButton {
                    text: root.showPassword ? "Hide" : "Show"
                    onClicked: root.showPassword = !root.showPassword
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                NovaButton {
                    text: "Cancel"
                    onClicked: {
                        passwordField.text = ""
                        root.passwordSheetOpen = false
                    }
                }
                NovaButton {
                    id: connectPwdBtn
                    text: "Join"
                    primary: true
                    onClicked: {
                        const pwd = passwordField.text
                        passwordField.text = ""
                        root.passwordSheetOpen = false
                        networkBackend.connectToNetwork(root.targetSsid, root.targetApPath, root.targetConnPath, root.targetSecurity, pwd)
                    }
                }
            }
        }
    }

    // Hidden Network Dialog Sheet
    NovaGlassSurface {
        visible: root.hiddenSheetOpen
        Layout.fillWidth: true
        Layout.preferredHeight: 215
        elevated: true
        cornerRadius: NovaTheme.cornerRadiusMedium

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            Text { text: "Join Hidden Wi-Fi Network"; font.pixelSize: 14; font.weight: Font.Bold; color: NovaTheme.textPrimary }

            NovaTextField {
                id: hiddenSsidField
                Layout.fillWidth: true
                placeholderText: "Network Name (SSID)"
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 6
                Text { text: "Security:"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                NovaSegmentedControl {
                    model: ["Open", "WPA2/WPA3"]
                    currentIndex: root.hiddenSecurity === "Open" ? 0 : 1
                    onActivated: function(idx) { root.hiddenSecurity = (idx === 0) ? "Open" : "WPA2/WPA3" }
                }
            }

            RowLayout {
                visible: root.hiddenSecurity !== "Open"
                Layout.fillWidth: true
                spacing: 8
                NovaTextField {
                    id: hiddenPassField
                    Layout.fillWidth: true
                    placeholderText: "Password"
                    echoMode: root.showHiddenPassword ? TextInput.Normal : TextInput.Password
                }
                NovaButton {
                    text: root.showHiddenPassword ? "Hide" : "Show"
                    onClicked: root.showHiddenPassword = !root.showHiddenPassword
                }
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                NovaButton {
                    text: "Cancel"
                    onClicked: {
                        hiddenPassField.text = ""
                        root.hiddenSheetOpen = false
                    }
                }
                NovaButton {
                    text: "Join"
                    primary: true
                    onClicked: {
                        const pwd = hiddenPassField.text
                        hiddenPassField.text = ""
                        root.hiddenSheetOpen = false
                        networkBackend.connectHiddenNetwork(hiddenSsidField.text, root.hiddenSecurity, pwd)
                    }
                }
            }
        }
    }

    // SecretAgent Challenge Sheet (when NetworkManager asks interactively for PSK)
    NovaGlassSurface {
        visible: networkBackend.hasPendingSecretRequest
        Layout.fillWidth: true
        Layout.preferredHeight: 160
        elevated: true
        cornerRadius: NovaTheme.cornerRadiusMedium

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            Text {
                text: "Authentication Required for \"" + networkBackend.pendingSecretSsid + "\""
                font.pixelSize: 14; font.weight: Font.Bold; color: NovaTheme.textPrimary
            }
            NovaTextField {
                id: agentSecretField
                Layout.fillWidth: true
                placeholderText: "Enter password..."
                echoMode: TextInput.Password
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                NovaButton {
                    text: "Cancel"
                    onClicked: {
                        agentSecretField.text = ""
                        networkBackend.respondSecretPrompt("", false)
                    }
                }
                NovaButton {
                    text: "Authenticate"
                    primary: true
                    onClicked: {
                        const pwd = agentSecretField.text
                        agentSecretField.text = ""
                        networkBackend.respondSecretPrompt(pwd, true)
                    }
                }
            }
        }
    }
}
