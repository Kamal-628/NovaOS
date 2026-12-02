import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Nova.DesignSystem
import Nova.AppKit

NovaAppWindow {
    id: root
    width: 1060
    height: 760
    minimumWidth: 780
    minimumHeight: 540
    title: "Nova Security Center"
    frameTitle: "Security Center"
    frameSubtitle: sec.assessedAt.length > 0 ? ("Last assessment: " + sec.assessedAt) : "Read-only system inspection"

    function stateColor(st) {
        if (st === "Enabled") return "#10B981";
        if (st === "Warning") return "#F59E0B";
        if (st === "Disabled") return "#EF4444";
        if (st === "Permission denied") return "#F97316";
        if (st === "Unsupported") return "#94A3B8";
        return "#64748B";
    }

    function stateBgColor(st) {
        if (st === "Enabled") return "#2210B981";
        if (st === "Warning") return "#22F59E0B";
        if (st === "Disabled") return "#22EF4444";
        if (st === "Permission denied") return "#22F97316";
        if (st === "Unsupported") return "#2094A3B8";
        return "#2064748B";
    }

    component StateBadge: Rectangle {
        property string label: "Unavailable"
        implicitWidth: badgeText.implicitWidth + 18
        implicitHeight: 24
        radius: 12
        color: root.stateBgColor(label)
        border.width: 1
        border.color: root.stateColor(label)

        Text {
            id: badgeText
            anchors.centerIn: parent
            text: label
            font.family: NovaTheme.fontFamilySans
            font.pixelSize: 11
            font.weight: Font.DemiBold
            color: root.stateColor(label)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        NovaToolbar {
            Text {
                text: "Security Posture"
                font.family: NovaTheme.fontFamilySans
                font.pixelSize: 14
                font.weight: Font.Bold
                color: NovaTheme.textPrimary
            }

            StateBadge {
                label: sec.overallState
            }

            Item { Layout.fillWidth: true }

            Text {
                text: "Read-only audit"
                font.family: NovaTheme.fontFamilyMono
                font.pixelSize: 11
                color: NovaTheme.textMuted
            }

            NovaButton {
                text: sec.busy ? "Inspecting..." : "Refresh"
                primary: true
                enabled: !sec.busy
                onClicked: sec.refreshNow()
            }
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth

            ColumnLayout {
                width: parent.width - 32
                x: 16
                y: 16
                spacing: 14

                // Service Unavailable / Error / Policy Notice Banner
                Rectangle {
                    visible: !sec.serviceAvailable || sec.lastError.length > 0 || sec.actionStatus.length > 0
                    Layout.fillWidth: true
                    implicitHeight: bannerText.implicitHeight + 16
                    radius: 8
                    color: (!sec.serviceAvailable || sec.lastError.length > 0) ? "#28EF4444" : "#220EA5E9"
                    border.width: 1
                    border.color: (!sec.serviceAvailable || sec.lastError.length > 0) ? "#EF4444" : "#0EA5E9"

                    Text {
                        id: bannerText
                        anchors.fill: parent
                        anchors.margins: 8
                        wrapMode: Text.WordWrap
                        text: sec.lastError.length > 0 ? sec.lastError : sec.actionStatus
                        font.pixelSize: 12
                        color: NovaTheme.textPrimary
                    }
                }

                // 1. Overall Security Assessment & Failed/Attention Checks
                NovaCard {
                    Layout.fillWidth: true
                    heading: "Overall Security Assessment"

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 4

                            Text {
                                text: sec.overallSummary || "Running security checks..."
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                                color: NovaTheme.textPrimary
                                wrapMode: Text.WordWrap
                                Layout.fillWidth: true
                            }

                            Text {
                                text: sec.assessedAt.length > 0
                                          ? ("Last successful assessment (UTC): " + sec.assessedAt)
                                          : "Assessment timestamp pending"
                                font.family: NovaTheme.fontFamilyMono
                                font.pixelSize: 11
                                color: NovaTheme.textMuted
                            }
                        }

                        StateBadge { label: sec.overallState }
                    }

                    // Transparent Check Rollup Strip
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Repeater {
                            model: [
                                { title: "Enabled", count: sec.enabledCount, st: "Enabled" },
                                { title: "Warning", count: sec.warningCount, st: "Warning" },
                                { title: "Disabled", count: sec.disabledCount, st: "Disabled" },
                                { title: "Denied", count: sec.permissionDeniedCount, st: "Permission denied" },
                                { title: "Unsupported", count: sec.unsupportedCount, st: "Unsupported" },
                                { title: "Unavailable", count: sec.unavailableCount, st: "Unavailable" }
                            ]
                            delegate: Rectangle {
                                required property var modelData
                                Layout.fillWidth: true
                                implicitHeight: 46
                                radius: 8
                                color: "#12FFFFFF"
                                border.width: 1
                                border.color: "#1FFFFFFF"

                                Column {
                                    anchors.centerIn: parent
                                    spacing: 1
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: modelData.count
                                        font.family: NovaTheme.fontFamilyMono
                                        font.pixelSize: 14
                                        font.weight: Font.Bold
                                        color: root.stateColor(modelData.st)
                                    }
                                    Text {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        text: modelData.title
                                        font.pixelSize: 10
                                        color: NovaTheme.textSecondary
                                    }
                                }
                            }
                        }
                    }

                    Text {
                        visible: sec.findings.length === 0 && sec.serviceAvailable
                        text: "All inspected security controls reported Enabled."
                        font.pixelSize: 12
                        color: "#10B981"
                    }

                    ColumnLayout {
                        visible: sec.findings.length > 0
                        Layout.fillWidth: true
                        spacing: 6

                        Text {
                            text: "Checks Requiring Attention or Unavailable in Environment"
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            color: NovaTheme.textSecondary
                        }

                        Repeater {
                            model: sec.findings
                            delegate: Rectangle {
                                required property var modelData
                                Layout.fillWidth: true
                                implicitHeight: findingCol.implicitHeight + 12
                                radius: 6
                                color: "#10FFFFFF"
                                border.width: 1
                                border.color: "#18FFFFFF"

                                ColumnLayout {
                                    id: findingCol
                                    anchors.fill: parent
                                    anchors.margins: 6
                                    spacing: 2

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            text: modelData.name
                                            font.pixelSize: 12
                                            font.weight: Font.Bold
                                            color: NovaTheme.textPrimary
                                        }
                                        Item { Layout.fillWidth: true }
                                        StateBadge { label: modelData.state }
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        text: modelData.summary
                                        font.pixelSize: 11
                                        color: NovaTheme.textSecondary
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        text: "Source: " + modelData.source
                                        font.family: NovaTheme.fontFamilyMono
                                        font.pixelSize: 10
                                        color: NovaTheme.textMuted
                                    }
                                }
                            }
                        }
                    }
                }

                // 2. SELinux & Firewall Side-by-Side
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 14

                    NovaCard {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        heading: "SELinux & Audit Logs"

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "Mode: " + (sec.selinuxMode || "Unknown") + "  ·  Policy: " + (sec.selinuxPolicy || "None")
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: NovaTheme.textPrimary
                                Layout.fillWidth: true
                            }
                            StateBadge { label: sec.selinuxState }
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: sec.selinuxExplanation || "No SELinux details available."
                            font.pixelSize: 12
                            color: NovaTheme.textSecondary
                        }

                        Text {
                            text: "Source: " + (sec.selinuxSource || "Unknown")
                            font.family: NovaTheme.fontFamilyMono
                            font.pixelSize: 10
                            color: NovaTheme.textMuted
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: "#1FFFFFFF" }

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "AVC Audit Denials"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: NovaTheme.textPrimary
                                Layout.fillWidth: true
                            }
                            StateBadge { label: sec.avcState }
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: sec.avcSummary || "Audit log status unknown."
                            font.pixelSize: 11
                            color: NovaTheme.textSecondary
                        }

                        Repeater {
                            model: sec.avcDenials
                            delegate: Text {
                                required property string modelData
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                text: modelData
                                font.family: NovaTheme.fontFamilyMono
                                font.pixelSize: 10
                                color: NovaTheme.textMuted
                            }
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        heading: "Firewall (FirewallD)"

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "Default Zone: " + (sec.firewallDefaultZone || "Unavailable")
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: NovaTheme.textPrimary
                                Layout.fillWidth: true
                            }
                            StateBadge { label: sec.firewallState }
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: sec.firewallDetail || "No firewall response."
                            font.pixelSize: 12
                            color: NovaTheme.textSecondary
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Source: " + (sec.firewallSource || "Unknown")
                            font.family: NovaTheme.fontFamilyMono
                            font.pixelSize: 10
                            color: NovaTheme.textMuted
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Active Zones: " + (sec.firewallActiveZones.length > 0 ? sec.firewallActiveZones.join(", ") : "None")
                                  + "\nInterfaces: " + (sec.firewallInterfaces.length > 0 ? sec.firewallInterfaces.join(", ") : "None")
                                  + "\nServices: " + (sec.firewallServices.length > 0 ? sec.firewallServices.join(", ") : "None")
                                  + "\nPorts: " + (sec.firewallPorts.length > 0 ? sec.firewallPorts.join(", ") : "None")
                            font.family: NovaTheme.fontFamilyMono
                            font.pixelSize: 11
                            color: NovaTheme.textSecondary
                        }

                        NovaButton {
                            text: "Inspect Firewall Polkit Authorization"
                            enabled: sec.serviceAvailable
                            onClicked: sec.checkPolicyAction("org.novaos.security.firewall-configure")
                        }
                    }
                }

                // 3. Storage Encryption & Boot Integrity / TPM
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 14

                    NovaCard {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        heading: "Storage Encryption (LUKS / dm-crypt)"

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: sec.storageSummary || "No storage telemetry"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: NovaTheme.textPrimary
                                wrapMode: Text.WordWrap
                                Layout.fillWidth: true
                            }
                            StateBadge { label: sec.storageState }
                        }

                        Text {
                            text: "Source: " + (sec.storageSource || "lsblk") + " (block metadata only; zero secrets read)"
                            font.family: NovaTheme.fontFamilyMono
                            font.pixelSize: 10
                            color: NovaTheme.textMuted
                        }

                        Repeater {
                            model: sec.storageDevices
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Text {
                                    text: modelData.name + " [" + modelData.type + "]"
                                    font.family: NovaTheme.fontFamilyMono
                                    font.pixelSize: 11
                                    color: NovaTheme.textPrimary
                                    Layout.preferredWidth: 140
                                }
                                Text {
                                    text: (modelData.fstype || "raw") + (modelData.mountpoint ? ("  ->  " + modelData.mountpoint) : "")
                                    font.family: NovaTheme.fontFamilyMono
                                    font.pixelSize: 11
                                    color: NovaTheme.textSecondary
                                    Layout.fillWidth: true
                                    elide: Text.ElideRight
                                }
                                Text {
                                    text: modelData.encrypted ? "Encrypted" : "Unencrypted"
                                    font.pixelSize: 11
                                    font.weight: Font.DemiBold
                                    color: modelData.encrypted ? "#10B981" : NovaTheme.textMuted
                                }
                            }
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        heading: "Boot Integrity & Hardware TPM"

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "UEFI Secure Boot"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: NovaTheme.textPrimary
                                Layout.fillWidth: true
                            }
                            StateBadge { label: sec.secureBootState }
                        }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: sec.secureBootSummary + " (" + sec.secureBootSource + ")"
                            font.pixelSize: 11
                            color: NovaTheme.textSecondary
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: "#1FFFFFFF" }

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "TPM Hardware"
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: NovaTheme.textPrimary
                                Layout.fillWidth: true
                            }
                            StateBadge { label: sec.tpmState }
                        }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: sec.tpmSummary + " (" + sec.tpmSource + ")"
                            font.pixelSize: 11
                            color: NovaTheme.textSecondary
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: "#1FFFFFFF" }

                        Text {
                            text: "Kernel & Bootloader Indicators"
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            color: NovaTheme.textPrimary
                        }
                        Repeater {
                            model: sec.bootIndicators
                            delegate: Text {
                                required property string modelData
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: "• " + modelData
                                font.family: NovaTheme.fontFamilyMono
                                font.pixelSize: 10
                                color: NovaTheme.textSecondary
                            }
                        }
                    }
                }

                // 4. Security Updates & Application Sandboxing
                NovaCard {
                    Layout.fillWidth: true
                    heading: "Security Updates & Application Sandboxing"

                    RowLayout {
                        Layout.fillWidth: true
                        Text {
                            text: "DNF5 Security & Package Updates"
                            font.pixelSize: 12
                            font.weight: Font.Bold
                            color: NovaTheme.textPrimary
                            Layout.fillWidth: true
                        }
                        StateBadge { label: sec.updatesState }
                    }
                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: (sec.updatesSummary || "Update state unknown.") + "  ·  Source: " + (sec.updatesSource || "dnf5")
                        font.pixelSize: 11
                        color: NovaTheme.textSecondary
                    }

                    Rectangle { Layout.fillWidth: true; height: 1; color: "#1FFFFFFF" }

                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 16
                        rowSpacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            ColumnLayout {
                                Layout.fillWidth: true
                                Text { text: "Flatpak Runtime"; font.pixelSize: 12; font.weight: Font.DemiBold; color: NovaTheme.textPrimary }
                                Text { text: sec.flatpakSummary; font.pixelSize: 11; color: NovaTheme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                            }
                            StateBadge { label: sec.flatpakState }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            ColumnLayout {
                                Layout.fillWidth: true
                                Text { text: "Bubblewrap (bwrap)"; font.pixelSize: 12; font.weight: Font.DemiBold; color: NovaTheme.textPrimary }
                                Text { text: sec.bwrapSummary; font.pixelSize: 11; color: NovaTheme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                            }
                            StateBadge { label: sec.bwrapState }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            ColumnLayout {
                                Layout.fillWidth: true
                                Text { text: "XDG Desktop Portal"; font.pixelSize: 12; font.weight: Font.DemiBold; color: NovaTheme.textPrimary }
                                Text { text: sec.portalSummary + " (" + sec.portalSource + ")"; font.pixelSize: 11; color: NovaTheme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                            }
                            StateBadge { label: sec.portalState }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            ColumnLayout {
                                Layout.fillWidth: true
                                Text { text: "Firejail"; font.pixelSize: 12; font.weight: Font.DemiBold; color: NovaTheme.textPrimary }
                                Text { text: sec.firejailSummary; font.pixelSize: 11; color: NovaTheme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                            }
                            StateBadge { label: sec.firejailState }
                        }
                    }

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: "Confinement Note: " + sec.selinuxConfinementNote
                        font.pixelSize: 11
                        color: NovaTheme.textMuted
                    }

                    Text {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: "Polkit Authority: " + (sec.polkitSummary || "Unavailable")
                        font.family: NovaTheme.fontFamilyMono
                        font.pixelSize: 10
                        color: NovaTheme.textMuted
                    }
                }
            }
        }
    }
}
