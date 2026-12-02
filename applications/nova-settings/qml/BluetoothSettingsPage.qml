import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Nova.DesignSystem
import Nova.AppKit

ColumnLayout {
    id: root
    Layout.fillWidth: true
    spacing: 12

    signal confirmRequested(string heading, string body, string confirmLabel, var callback)

    // Header & Adapter Power Card
    NovaCard {
        Layout.fillWidth: true
        heading: "Bluetooth"

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Column {
                Layout.fillWidth: true
                spacing: 2
                Text { text: "Bluetooth"; font.pixelSize: 15; font.weight: Font.Bold; color: NovaTheme.textPrimary }
                Text { text: bluetoothBackend.serviceStatus; font.pixelSize: 12; color: NovaTheme.textSecondary }
            }

            NovaSwitch {
                enabledState: bluetoothBackend.available && bluetoothBackend.adapters.length > 0
                checked: bluetoothBackend.powered
                onToggled: function(val) { bluetoothBackend.setPowered(val) }
            }
        }

        // Multi-Adapter Switcher
        RowLayout {
            visible: bluetoothBackend.adapters.length > 1
            Layout.fillWidth: true
            spacing: 8
            Text { text: "Controller:"; font.pixelSize: 12; color: NovaTheme.textSecondary }
            Repeater {
                model: bluetoothBackend.adapters
                delegate: NovaButton {
                    required property var modelData
                    text: modelData.name + " (" + modelData.address + ")"
                    primary: modelData.objectPath === bluetoothBackend.selectedAdapterPath
                    onClicked: bluetoothBackend.selectAdapter(modelData.objectPath)
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            NovaButton {
                text: bluetoothBackend.discovering ? "Stop Discovery" : "Scan Nearby Devices"
                primary: !bluetoothBackend.discovering
                enabled: bluetoothBackend.available && bluetoothBackend.powered
                onClicked: bluetoothBackend.discovering ? bluetoothBackend.stopDiscovery() : bluetoothBackend.startDiscovery()
            }

            NovaButton {
                text: "Refresh"
                onClicked: bluetoothBackend.refreshAll()
            }

            Item { Layout.fillWidth: true }

            Text {
                visible: bluetoothBackend.agentRegistered
                text: "Pairing Agent Active"
                font.pixelSize: 11; color: NovaTheme.textMuted
            }
        }

        // Error or Action Status Banner
        Rectangle {
            visible: bluetoothBackend.lastError.length > 0 || bluetoothBackend.actionStatus.length > 0
            Layout.fillWidth: true
            implicitHeight: btMsg.implicitHeight + 14
            radius: 7
            color: bluetoothBackend.lastError.length > 0 ? "#28EF4444" : "#220EA5E9"
            border.width: 1
            border.color: bluetoothBackend.lastError.length > 0 ? "#EF4444" : NovaTheme.accentColor

            Text {
                id: btMsg
                anchors.fill: parent
                anchors.margins: 7
                wrapMode: Text.WordWrap
                text: bluetoothBackend.lastError.length > 0 ? bluetoothBackend.lastError : bluetoothBackend.actionStatus
                font.pixelSize: 12; color: NovaTheme.textPrimary
            }
        }
    }

    // Pairing Passkey Confirmation / PIN Dialog
    NovaGlassSurface {
        visible: bluetoothBackend.pairingPromptVisible
        Layout.fillWidth: true
        Layout.preferredHeight: bluetoothBackend.pairingMode === "confirm" || bluetoothBackend.pairingMode === "authorize" ? 132 : 168
        elevated: true
        cornerRadius: NovaTheme.cornerRadiusMedium

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 16
            spacing: 10

            Text {
                text: "Bluetooth Pairing Request · " + bluetoothBackend.pairingDeviceName
                font.pixelSize: 14; font.weight: Font.Bold; color: NovaTheme.textPrimary
            }

            Text {
                visible: bluetoothBackend.pairingMode === "confirm"
                text: "Confirm the code shown on this device matches: " + bluetoothBackend.pairingPasskey
                font.family: NovaTheme.fontFamilyMono
                font.pixelSize: 14
                font.weight: Font.Bold
                color: NovaTheme.accentColor
            }

            Text {
                visible: bluetoothBackend.pairingMode === "authorize"
                text: "Allow this device to pair and connect?"
                font.pixelSize: 12; color: NovaTheme.textSecondary
            }

            NovaTextField {
                id: pinInputField
                visible: bluetoothBackend.pairingMode === "pin" || bluetoothBackend.pairingMode === "passkey-input"
                Layout.fillWidth: true
                placeholderText: bluetoothBackend.pairingMode === "pin" ? "Enter PIN..." : "Enter 6-digit passkey..."
            }

            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                NovaButton {
                    text: "Decline"
                    onClicked: {
                        pinInputField.text = ""
                        bluetoothBackend.respondPairingPrompt(false, "")
                    }
                }
                NovaButton {
                    text: bluetoothBackend.pairingMode === "confirm" ? "Confirm Match" : "Pair"
                    primary: true
                    onClicked: {
                        const txt = pinInputField.text
                        pinInputField.text = ""
                        bluetoothBackend.respondPairingPrompt(true, txt)
                    }
                }
            }
        }
    }

    // Connected Devices
    NovaCard {
        visible: bluetoothBackend.connectedDevices.length > 0
        Layout.fillWidth: true
        heading: "Connected Devices (" + bluetoothBackend.connectedDevices.length + ")"

        Repeater {
            model: bluetoothBackend.connectedDevices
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

                    Text { text: modelData.glyph; font.pixelSize: 18 }

                    Column {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: modelData.name + " · Connected"
                            font.pixelSize: 13; font.weight: Font.Bold; color: NovaTheme.textPrimary
                            elide: Text.ElideRight
                        }
                        Text {
                            text: modelData.category + " · " + modelData.address
                                  + (modelData.batteryPercent >= 0 ? " · Battery " + modelData.batteryPercent + "%" : "")
                            font.pixelSize: 11; color: NovaTheme.textMuted
                        }
                    }

                    NovaButton { text: "Details"; onClicked: bluetoothBackend.inspectDevice(modelData.objectPath) }
                    NovaButton { text: "Disconnect"; onClicked: bluetoothBackend.disconnectDevice(modelData.objectPath) }
                    NovaButton {
                        text: "Forget"
                        onClicked: {
                            const devPath = modelData.objectPath
                            root.confirmRequested("Remove Bluetooth Device?",
                                                  "Forget \"" + modelData.name + "\"? You will need to pair it again.",
                                                  "Forget",
                                                  function() { bluetoothBackend.removeDevice(devPath) })
                        }
                    }
                }
            }
        }
    }

    // Paired (Offline) Devices
    NovaCard {
        Layout.fillWidth: true
        heading: "My Paired Devices (" + bluetoothBackend.pairedDevices.length + ")"

        Text {
            visible: bluetoothBackend.pairedDevices.length === 0
            text: "No disconnected paired devices."
            font.pixelSize: 12; color: NovaTheme.textMuted
        }

        Repeater {
            model: bluetoothBackend.pairedDevices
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

                    Text { text: modelData.glyph; font.pixelSize: 18 }

                    Column {
                        Layout.fillWidth: true
                        spacing: 2
                        Text { text: modelData.name; font.pixelSize: 13; font.weight: Font.DemiBold; color: NovaTheme.textPrimary }
                        Text { text: modelData.category + " · " + modelData.address; font.pixelSize: 11; color: NovaTheme.textMuted }
                    }

                    NovaButton { text: "Details"; onClicked: bluetoothBackend.inspectDevice(modelData.objectPath) }
                    NovaButton {
                        text: "Connect"
                        primary: true
                        enabled: bluetoothBackend.powered
                        onClicked: bluetoothBackend.connectDevice(modelData.objectPath)
                    }
                    NovaButton {
                        text: "Forget"
                        onClicked: {
                            const devPath = modelData.objectPath
                            root.confirmRequested("Remove Bluetooth Device?",
                                                  "Forget \"" + modelData.name + "\"?",
                                                  "Forget",
                                                  function() { bluetoothBackend.removeDevice(devPath) })
                        }
                    }
                }
            }
        }
    }

    // Nearby Unpaired Devices
    NovaCard {
        Layout.fillWidth: true
        heading: "Nearby Devices (" + bluetoothBackend.nearbyDevices.length + ")"

        Text {
            visible: bluetoothBackend.nearbyDevices.length === 0
            text: bluetoothBackend.powered
                  ? "Use Scan Nearby Devices to discover nearby accessories."
                  : "Turn Bluetooth on to discover nearby devices."
            font.pixelSize: 12; color: NovaTheme.textMuted
        }

        Repeater {
            model: bluetoothBackend.nearbyDevices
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

                    Text { text: modelData.glyph; font.pixelSize: 18 }

                    Column {
                        Layout.fillWidth: true
                        spacing: 2
                        Text { text: modelData.name; font.pixelSize: 13; font.weight: Font.DemiBold; color: NovaTheme.textPrimary }
                        Text {
                            text: modelData.category + " · " + modelData.address
                                  + (modelData.hasRssi ? " · Signal " + modelData.rssi + " dBm" : "")
                            font.pixelSize: 11; color: NovaTheme.textMuted
                        }
                    }

                    NovaButton { text: "Details"; onClicked: bluetoothBackend.inspectDevice(modelData.objectPath) }
                    NovaButton {
                        text: "Pair"
                        primary: true
                        enabled: bluetoothBackend.powered
                        onClicked: bluetoothBackend.pairDevice(modelData.objectPath)
                    }
                }
            }
        }
    }

    // Selected Device Details Panel
    NovaCard {
        visible: bluetoothBackend.selectedDevice.name !== undefined
        Layout.fillWidth: true
        heading: "Device Details · " + (bluetoothBackend.selectedDevice.name || "")

        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 16
            rowSpacing: 5

            Text { text: "Category"; font.pixelSize: 12; color: NovaTheme.textMuted }
            Text { text: bluetoothBackend.selectedDevice.category || ""; font.pixelSize: 12; color: NovaTheme.textPrimary }

            Text { text: "MAC Address"; font.pixelSize: 12; color: NovaTheme.textMuted }
            Text { text: bluetoothBackend.selectedDevice.address || ""; font.family: NovaTheme.fontFamilyMono; font.pixelSize: 12; color: NovaTheme.textPrimary }

            Text { text: "State"; font.pixelSize: 12; color: NovaTheme.textMuted }
            Text {
                text: (bluetoothBackend.selectedDevice.connected ? "Connected" : "Disconnected")
                      + (bluetoothBackend.selectedDevice.paired ? " · Paired" : " · Unpaired")
                      + (bluetoothBackend.selectedDevice.trusted ? " · Trusted" : "")
                font.pixelSize: 12; color: NovaTheme.textPrimary
            }

            Text { text: "Battery"; font.pixelSize: 12; color: NovaTheme.textMuted }
            Text {
                text: (bluetoothBackend.selectedDevice.batteryPercent >= 0)
                          ? (bluetoothBackend.selectedDevice.batteryPercent + "%")
                          : "Not reported by device"
                font.pixelSize: 12; color: NovaTheme.textPrimary
            }

            Text { text: "Signal (RSSI)"; font.pixelSize: 12; color: NovaTheme.textMuted }
            Text {
                text: bluetoothBackend.selectedDevice.hasRssi
                          ? (bluetoothBackend.selectedDevice.rssi + " dBm")
                          : "Unavailable"
                font.family: NovaTheme.fontFamilyMono
                font.pixelSize: 12; color: NovaTheme.textPrimary
            }
        }
    }
}
