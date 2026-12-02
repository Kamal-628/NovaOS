import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Nova.DesignSystem
import Nova.AppKit

NovaAppWindow {
    id: root
    width: 1100
    height: 780
    minimumWidth: 820
    minimumHeight: 560
    title: "Nova Update & Recovery"
    frameTitle: "Update & Recovery"
    frameSubtitle: updater.dnf5Version.length > 0
                       ? ("DNF5 " + updater.dnf5Version + "  ·  " + (updater.assessedAt || "Ready"))
                       : "DNF5 & Btrfs inspection"

    property int activeTab: 0

    function badgeColor(st) {
        if (st === "UpToDate" || st === "Trusted" || st === "Ready" || st === "Available" || st === "PlanReady" || st === "Verified" || st === "Ok" || st === "Readable") return "#10B981";
        if (st === "PartialTrust" || st === "UpdatesAvailable" || st === "Limited" || st === "Partial") return "#F59E0B";
        if (st.indexOf("Interrupted") === 0 || st === "Untrusted" || st === "InvalidSignature" || st === "MissingKey" || st === "Error" || st === "MetadataUnavailable" || st === "InsufficientSpace") return "#EF4444";
        return "#64748B";
    }

    function badgeBg(st) {
        if (st === "UpToDate" || st === "Trusted" || st === "Ready" || st === "Available" || st === "PlanReady" || st === "Verified" || st === "Ok" || st === "Readable") return "#2210B981";
        if (st === "PartialTrust" || st === "UpdatesAvailable" || st === "Limited" || st === "Partial") return "#22F59E0B";
        if (st.indexOf("Interrupted") === 0 || st === "Untrusted" || st === "InvalidSignature" || st === "MissingKey" || st === "Error" || st === "MetadataUnavailable" || st === "InsufficientSpace") return "#22EF4444";
        return "#2064748B";
    }

    component StatusPill: Rectangle {
        property string label: "Unavailable"
        implicitWidth: pillLbl.implicitWidth + 16
        implicitHeight: 22
        radius: 11
        color: root.badgeBg(label)
        border.width: 1
        border.color: root.badgeColor(label)

        Text {
            id: pillLbl
            anchors.centerIn: parent
            text: label
            font.family: NovaTheme.fontFamilySans
            font.pixelSize: 11
            font.weight: Font.DemiBold
            color: root.badgeColor(label)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        NovaToolbar {
            Row {
                spacing: 6
                NovaButton { text: "Updates & Trust"; primary: root.activeTab === 0; onClicked: root.activeTab = 0 }
                NovaButton { text: "Snapshots & Recovery"; primary: root.activeTab === 1; onClicked: root.activeTab = 1 }
                NovaButton { text: "History & Audit"; primary: root.activeTab === 2; onClicked: root.activeTab = 2 }
            }

            Item { Layout.fillWidth: true }

            StatusPill { label: updater.dnfState }

            NovaButton {
                text: "Polkit Check"
                enabled: updater.serviceAvailable && !updater.busy
                onClicked: updater.refreshMetadataPolkit()
            }

            NovaButton {
                text: updater.busy ? "Checking..." : "Refresh"
                primary: true
                enabled: !updater.busy
                onClicked: updater.refreshNow()
            }
        }

        ProgressBar {
            Layout.fillWidth: true
            implicitHeight: 3
            visible: updater.busy
            indeterminate: true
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

                // Service Unavailable / Error / Polkit Status Banner
                Rectangle {
                    visible: !updater.serviceAvailable || updater.lastError.length > 0 || updater.actionStatus.length > 0 || updater.interruptedTransactions > 0
                    Layout.fillWidth: true
                    implicitHeight: alertText.implicitHeight + 16
                    radius: 8
                    color: (!updater.serviceAvailable || updater.lastError.length > 0 || updater.interruptedTransactions > 0) ? "#28EF4444" : "#220EA5E9"
                    border.width: 1
                    border.color: (!updater.serviceAvailable || updater.lastError.length > 0 || updater.interruptedTransactions > 0) ? "#EF4444" : "#0EA5E9"

                    Text {
                        id: alertText
                        anchors.fill: parent
                        anchors.margins: 8
                        wrapMode: Text.WordWrap
                        text: {
                            var lines = [];
                            if (updater.lastError.length > 0) lines.push(updater.lastError);
                            if (updater.interruptedTransactions > 0) {
                                lines.push("Warning: " + updater.interruptedTransactions + " interrupted or failed DNF5 history transaction(s) detected.");
                            }
                            if (updater.actionStatus.length > 0) lines.push(updater.actionStatus);
                            return lines.join("\n");
                        }
                        font.pixelSize: 12
                        color: NovaTheme.textPrimary
                    }
                }

                // Summary Strip (Visible across all tabs)
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Pending Updates"
                        Text {
                            text: updater.totalUpdates + " package(s)  (" + updater.securityUpdates + " security)"
                            font.pixelSize: 15; font.weight: Font.Bold; color: NovaTheme.textPrimary
                        }
                        Text {
                            text: updater.dnfMessage
                            font.pixelSize: 11; color: NovaTheme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Repository GPG Trust"
                        Text {
                            text: updater.trustedRepos + " protected  ·  " + updater.untrustedRepos + " untrusted"
                            font.pixelSize: 15; font.weight: Font.Bold
                            color: updater.untrustedRepos > 0 ? "#EF4444" : "#10B981"
                        }
                        Text {
                            text: updater.gpgKeys.length + " RPM OpenPGP pubkey(s) imported"
                            font.pixelSize: 11; color: NovaTheme.textSecondary
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Btrfs Snapshot Layout"
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: (updater.rootFstype || "unknown") + " (" + (updater.layoutKind || "—") + ")"
                                font.pixelSize: 13; font.weight: Font.Bold; color: NovaTheme.textPrimary
                                Layout.fillWidth: true
                            }
                            StatusPill { label: updater.snapshotReadinessState }
                        }
                        Text {
                            text: updater.snapshots.length + " snapshot(s)  ·  " + updater.rootSpaceSummary
                            font.pixelSize: 11; color: NovaTheme.textSecondary
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Rollback & Recovery"
                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: updater.bootMode || "Unknown"
                                font.pixelSize: 13; font.weight: Font.Bold; color: NovaTheme.textPrimary
                                Layout.fillWidth: true
                            }
                            StatusPill { label: updater.rollbackStatus }
                        }
                        Text {
                            text: "Env: " + updater.recoveryEnvState + "  ·  Candidate: " + (updater.rollbackCandidateId > 0 ? ("#" + updater.rollbackCandidateId) : "None")
                            font.pixelSize: 11; color: NovaTheme.textSecondary
                        }
                    }
                }

                // TAB 0: UPDATES, REPO TRUST & RPM VERIFIER
                ColumnLayout {
                    visible: root.activeTab === 0
                    Layout.fillWidth: true
                    spacing: 14

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Available Software Updates & Security Advisories"

                        Text {
                            visible: updater.metadataError.length > 0
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Repository Metadata Error: " + updater.metadataError
                            font.pixelSize: 12; color: "#EF4444"
                        }

                        Text {
                            visible: updater.updates.length === 0 && updater.metadataError.length === 0
                            text: "No pending package upgrades in cached DNF5 metadata."
                            font.pixelSize: 12; color: NovaTheme.textSecondary
                        }

                        Repeater {
                            model: updater.updates
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 10
                                Text {
                                    text: modelData.name + "." + modelData.arch
                                    font.pixelSize: 12; font.weight: Font.Bold; color: NovaTheme.textPrimary
                                    Layout.preferredWidth: 210; elide: Text.ElideRight
                                }
                                Text {
                                    text: modelData.installedVersion + "  →  " + modelData.availableVersion
                                    font.family: NovaTheme.fontFamilyMono; font.pixelSize: 11; color: NovaTheme.textSecondary
                                    Layout.fillWidth: true; elide: Text.ElideRight
                                }
                                Text {
                                    text: modelData.repository
                                    font.family: NovaTheme.fontFamilyMono; font.pixelSize: 11; color: NovaTheme.textMuted
                                    Layout.preferredWidth: 130; elide: Text.ElideRight
                                }
                                StatusPill {
                                    visible: modelData.isSecurity
                                    label: modelData.advisoryId.length > 0 ? ("Security: " + modelData.advisoryId) : "Security"
                                }
                            }
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "RPM Package Signature Verification (rpmkeys -K)"

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            NovaTextField {
                                id: rpmInput
                                Layout.fillWidth: true
                                placeholderText: "/path/to/local/package.rpm"
                            }
                            NovaButton {
                                text: "Verify Signature"
                                primary: true
                                enabled: updater.serviceAvailable && rpmInput.text.length > 0
                                onClicked: updater.verifyRpmPackage(rpmInput.text)
                            }
                        }

                        Text {
                            visible: updater.rpmVerifyStatus.length > 0
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: updater.rpmVerifyStatus
                            font.family: NovaTheme.fontFamilyMono
                            font.pixelSize: 11
                            color: NovaTheme.textPrimary
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Repository Trust & OpenPGP Verification Policy"

                        Text {
                            text: "Policy: signature checking cannot be silently disabled, and unknown OpenPGP keys are never auto-trusted.  ·  DNF5 Daemon: " + updater.dnfDaemonDetail
                            font.pixelSize: 11; color: NovaTheme.textMuted; wrapMode: Text.WordWrap; Layout.fillWidth: true
                        }

                        Repeater {
                            model: updater.repos
                            delegate: Rectangle {
                                required property var modelData
                                Layout.fillWidth: true
                                implicitHeight: repoCol.implicitHeight + 12
                                radius: 6
                                color: "#10FFFFFF"
                                border.width: 1
                                border.color: "#1AFFFFFF"

                                ColumnLayout {
                                    id: repoCol
                                    anchors.fill: parent
                                    anchors.margins: 6
                                    spacing: 2

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            text: modelData.id + (modelData.enabled ? " (enabled)" : " (disabled)")
                                            font.pixelSize: 12; font.weight: Font.Bold
                                            color: modelData.enabled ? NovaTheme.textPrimary : NovaTheme.textMuted
                                        }
                                        Text {
                                            text: " · " + modelData.name
                                            font.pixelSize: 11; color: NovaTheme.textSecondary
                                            Layout.fillWidth: true; elide: Text.ElideRight
                                        }
                                        StatusPill { label: modelData.trustState }
                                    }

                                    Text {
                                        Layout.fillWidth: true
                                        wrapMode: Text.WordWrap
                                        text: modelData.trustDetail + "  ·  pkg_gpgcheck=" + modelData.pkgGpgCheck + "  repo_gpgcheck=" + modelData.repoGpgCheck
                                        font.family: NovaTheme.fontFamilyMono; font.pixelSize: 10; color: NovaTheme.textSecondary
                                    }
                                }
                            }
                        }

                        Text {
                            text: "Imported RPM Public Keys"
                            font.pixelSize: 12; font.weight: Font.DemiBold; color: NovaTheme.textPrimary
                        }
                        Repeater {
                            model: updater.gpgKeys
                            delegate: Text {
                                required property var modelData
                                Layout.fillWidth: true
                                elide: Text.ElideRight
                                text: modelData.nevra + " — " + modelData.summary
                                font.family: NovaTheme.fontFamilyMono; font.pixelSize: 10; color: NovaTheme.textMuted
                            }
                        }
                    }
                }

                // TAB 1: BTRFS SNAPSHOTS & RECOVERY FOUNDATION
                ColumnLayout {
                    visible: root.activeTab === 1
                    Layout.fillWidth: true
                    spacing: 14

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Btrfs Filesystem & Snapshot Readiness"

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "Active System: " + updater.activeBootedSystem
                                font.family: NovaTheme.fontFamilyMono; font.pixelSize: 11; color: NovaTheme.textPrimary
                                Layout.fillWidth: true
                            }
                            StatusPill { label: updater.snapshotReadinessState }
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: updater.snapshotReadinessDetail
                            font.pixelSize: 12; color: NovaTheme.textSecondary
                        }

                        Row {
                            spacing: 8
                            NovaButton {
                                text: "Inspect Pre-Update Snapshot Policy (Polkit)"
                                enabled: updater.serviceAvailable
                                onClicked: updater.planSnapshotAction("preview-pre-update", "")
                            }
                            NovaButton {
                                text: "Validate Rollback Plan (Polkit)"
                                enabled: updater.serviceAvailable && updater.rollbackCandidateId > 0
                                onClicked: updater.planSnapshotAction("plan-rollback", String(updater.rollbackCandidateId))
                            }
                        }

                        Text {
                            visible: updater.snapshots.length === 0
                            text: "No Btrfs root snapshots detected or snapshot inspection requires elevated privileges."
                            font.pixelSize: 11; color: NovaTheme.textMuted
                        }

                        Repeater {
                            model: updater.snapshots
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Text {
                                    text: "#" + modelData.id + "  " + modelData.subvolPath + " (" + modelData.tool + ")"
                                    font.family: NovaTheme.fontFamilyMono; font.pixelSize: 11; color: NovaTheme.textPrimary
                                    Layout.preferredWidth: 260; elide: Text.ElideRight
                                }
                                Text {
                                    text: modelData.description
                                    font.pixelSize: 11; color: NovaTheme.textSecondary
                                    Layout.fillWidth: true; elide: Text.ElideRight
                                }
                                StatusPill {
                                    label: modelData.isActive ? "ActiveBooted" : (modelData.protectsUserData ? "UserDataProtected" : (modelData.pinned ? "Pinned" : "Healthy"))
                                }
                            }
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Recovery Environment & Rollback Architecture"

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "Recovery Environment: " + updater.recoveryEnvDetail
                                font.pixelSize: 12; color: NovaTheme.textPrimary; wrapMode: Text.WordWrap; Layout.fillWidth: true
                            }
                            StatusPill { label: updater.recoveryEnvState }
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Boot Entries (" + updater.bootEntriesState + "): " + updater.bootEntriesDetail
                            font.family: NovaTheme.fontFamilyMono; font.pixelSize: 11; color: NovaTheme.textSecondary
                        }

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: "Rollback Posture (" + updater.rollbackStatus + "): " + updater.rollbackExplanation
                            font.pixelSize: 12; color: NovaTheme.textPrimary
                        }

                        Text { text: "Recovery Safeguards & Instructions"; font.pixelSize: 12; font.weight: Font.Bold; color: NovaTheme.textPrimary }
                        Repeater {
                            model: updater.recoveryInstructions
                            delegate: Text {
                                required property string modelData
                                Layout.fillWidth: true; wrapMode: Text.WordWrap
                                text: "• " + modelData
                                font.pixelSize: 11; color: NovaTheme.textSecondary
                            }
                        }

                        Text { text: "Implemented in This Foundation"; font.pixelSize: 12; font.weight: Font.Bold; color: "#10B981" }
                        Repeater {
                            model: updater.implementedCapabilities
                            delegate: Text {
                                required property string modelData
                                Layout.fillWidth: true; wrapMode: Text.WordWrap
                                text: "✓ " + modelData
                                font.pixelSize: 11; color: NovaTheme.textSecondary
                            }
                        }

                        Text { text: "Planned Execution Infrastructure (Phase 5/7)"; font.pixelSize: 12; font.weight: Font.Bold; color: "#F59E0B" }
                        Repeater {
                            model: updater.plannedCapabilities
                            delegate: Text {
                                required property string modelData
                                Layout.fillWidth: true; wrapMode: Text.WordWrap
                                text: "◦ " + modelData
                                font.pixelSize: 11; color: NovaTheme.textMuted
                            }
                        }
                    }
                }

                // TAB 2: UPDATE HISTORY & AUDIT LOG
                ColumnLayout {
                    visible: root.activeTab === 2
                    Layout.fillWidth: true
                    spacing: 14

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "DNF5 Transaction History"

                        Repeater {
                            model: updater.history
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 10
                                Text {
                                    text: "#" + modelData.id
                                    font.family: NovaTheme.fontFamilyMono; font.pixelSize: 11; font.weight: Font.Bold
                                    color: NovaTheme.textPrimary; Layout.preferredWidth: 44
                                }
                                Text {
                                    text: modelData.commandLine || "(system transaction)"
                                    font.family: NovaTheme.fontFamilyMono; font.pixelSize: 11; color: NovaTheme.textSecondary
                                    Layout.fillWidth: true; elide: Text.ElideRight
                                }
                                Text {
                                    text: modelData.alteredCount + " pkg(s)"
                                    font.family: NovaTheme.fontFamilyMono; font.pixelSize: 11; color: NovaTheme.textMuted
                                    Layout.preferredWidth: 72
                                }
                                StatusPill { label: modelData.interrupted ? ("Interrupted: " + modelData.status) : modelData.status }
                            }
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Updater Service Audit Log & Polkit Status"

                        Text {
                            Layout.fillWidth: true; wrapMode: Text.WordWrap
                            text: "Polkit Authority: " + (updater.polkitSummary || "Unavailable")
                            font.family: NovaTheme.fontFamilyMono; font.pixelSize: 10; color: NovaTheme.textSecondary
                        }

                        Repeater {
                            model: updater.auditTrail
                            delegate: Text {
                                required property string modelData
                                Layout.fillWidth: true; wrapMode: Text.WordWrap
                                text: modelData
                                font.family: NovaTheme.fontFamilyMono; font.pixelSize: 10; color: NovaTheme.textMuted
                            }
                        }
                    }
                }
            }
        }
    }
}
