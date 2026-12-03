import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Nova.DesignSystem
import Nova.AppKit

NovaAppWindow {
    id: root
    width: 1120
    height: 790
    minimumWidth: 840
    minimumHeight: 580
    title: "Nova Backup"
    frameTitle: "Nova Backup & Restore"
    frameSubtitle: backup.destPath.length > 0 ? ("Destination: " + backup.destPath) : "Select backup destination"

    property int activeTab: 0
    property string selectedMode: "Incremental"
    property string selectedRestoreRel: ""
    property bool confirmOverwrite: false

    function stateColor(st) {
        if (st === "Completed" || st === "Verified" || st === "Connected") return "#10B981";
        if (st === "Interrupted" || st === "Partial" || st === "Incomplete") return "#F59E0B";
        if (st === "Corrupted" || st === "Failed" || st === "Disconnected") return "#EF4444";
        return "#64748B";
    }

    function stateBg(st) {
        if (st === "Completed" || st === "Verified" || st === "Connected") return "#2210B981";
        if (st === "Interrupted" || st === "Partial" || st === "Incomplete") return "#22F59E0B";
        if (st === "Corrupted" || st === "Failed" || st === "Disconnected") return "#22EF4444";
        return "#2064748B";
    }

    component StatusPill: Rectangle {
        property string label: "Unknown"
        implicitWidth: lbl.implicitWidth + 16
        implicitHeight: 22
        radius: 11
        color: root.stateBg(label)
        border.width: 1
        border.color: root.stateColor(label)

        Text {
            id: lbl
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
            Row {
                spacing: 6
                NovaButton { text: "Dashboard & Backups"; primary: root.activeTab === 0; onClicked: root.activeTab = 0 }
                NovaButton { text: "Restore Files"; primary: root.activeTab === 1; onClicked: root.activeTab = 1 }
                NovaButton { text: "Destinations & Schedule"; primary: root.activeTab === 2; onClicked: root.activeTab = 2 }
            }

            Item { Layout.fillWidth: true }

            StatusPill { label: backup.destConnected ? "Connected" : "Disconnected" }

            NovaButton {
                text: backup.busy ? "Working..." : "Refresh"
                primary: true
                enabled: !backup.busy
                onClicked: backup.refreshNow()
            }
        }

        ProgressBar {
            Layout.fillWidth: true
            implicitHeight: 3
            visible: backup.busy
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

                // Error / Status Banner
                Rectangle {
                    visible: !backup.serviceAvailable || backup.lastError.length > 0 || backup.actionStatus.length > 0
                    Layout.fillWidth: true
                    implicitHeight: bannerTxt.implicitHeight + 16
                    radius: 8
                    color: (!backup.serviceAvailable || backup.lastError.length > 0) ? "#28EF4444" : "#220D9488"
                    border.width: 1
                    border.color: (!backup.serviceAvailable || backup.lastError.length > 0) ? "#EF4444" : "#0D9488"

                    Text {
                        id: bannerTxt
                        anchors.fill: parent
                        anchors.margins: 8
                        wrapMode: Text.WordWrap
                        text: backup.lastError.length > 0 ? backup.lastError : backup.actionStatus
                        font.pixelSize: 12
                        color: NovaTheme.textPrimary
                    }
                }

                // Overview Cards
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 12

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Backup Destination"
                        Text {
                            text: backup.destPath.length > 0 ? backup.destPath : "No destination selected"
                            font.family: NovaTheme.fontFamilyMono; font.pixelSize: 12; font.weight: Font.Bold
                            color: NovaTheme.textPrimary; elide: Text.ElideMiddle; Layout.fillWidth: true
                        }
                        Text {
                            text: backup.destDetail + "  ·  " + backup.destSpaceSummary
                            font.pixelSize: 11; color: NovaTheme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Authenticated Encryption"
                        Text {
                            text: backup.cryptoSummary || "OpenSSL AES-256-GCM"
                            font.pixelSize: 12; font.weight: Font.Bold; color: "#10B981"
                            wrapMode: Text.WordWrap; Layout.fillWidth: true
                        }
                        Text {
                            text: "Keyring (Secret Service): " + (backup.keyringAvailable ? "Available" : "Unavailable") + "  ·  Passphrases never saved in config/logs"
                            font.pixelSize: 10; color: NovaTheme.textMuted; wrapMode: Text.WordWrap; Layout.fillWidth: true
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Schedule & Timeline"
                        Text {
                            text: backup.backups.length + " snapshot(s)  ·  " + backup.scheduleFrequency + (backup.schedulePaused ? " (Paused)" : "")
                            font.pixelSize: 13; font.weight: Font.Bold; color: NovaTheme.textPrimary
                        }
                        Text {
                            text: "Retention keep: " + backup.scheduleKeepCount + "  ·  " + (backup.lastNotification || "Ready")
                            font.pixelSize: 11; color: NovaTheme.textSecondary; elide: Text.ElideRight; Layout.fillWidth: true
                        }
                    }
                }

                // TAB 0: DASHBOARD, START BACKUP & HISTORY TIMELINE
                ColumnLayout {
                    visible: root.activeTab === 0
                    Layout.fillWidth: true
                    spacing: 14

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Start New Backup"

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 8

                            Text { text: "Destination Directory"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 8
                                NovaTextField {
                                    id: destField
                                    Layout.fillWidth: true
                                    text: backup.destPath
                                    placeholderText: "/mnt/backup or /home/user/Backups"
                                }
                                NovaButton {
                                    text: "Load"
                                    enabled: !backup.busy && destField.text.length > 0
                                    onClicked: backup.destPath = destField.text
                                }
                            }

                            Text { text: "Source Paths (comma-separated)"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                            NovaTextField {
                                id: sourcesField
                                Layout.fillWidth: true
                                text: backup.scheduleSources.join(", ")
                                placeholderText: "/home/user/Documents, /home/user/Projects"
                            }

                            Text { text: "Encryption Passphrase (optional)"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                            NovaTextField {
                                id: passField
                                Layout.fillWidth: true
                                echoMode: TextInput.Password
                                placeholderText: "Leave empty for unencrypted verified backup or enter passphrase for AES-256-GCM"
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            Text { text: "Backup Mode:"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                            NovaButton { text: "Incremental"; primary: root.selectedMode === "Incremental"; onClicked: root.selectedMode = "Incremental" }
                            NovaButton { text: "Full"; primary: root.selectedMode === "Full"; onClicked: root.selectedMode = "Full" }

                            Item { Layout.fillWidth: true }

                            NovaButton {
                                text: backup.busy ? "Backing Up..." : "Start Backup"
                                primary: true
                                enabled: backup.serviceAvailable && !backup.busy && destField.text.length > 0 && sourcesField.text.length > 0
                                onClicked: {
                                    backup.destPath = destField.text
                                    var list = sourcesField.text.split(",").map(function(s) { return s.trim(); }).filter(function(s) { return s.length > 0; });
                                    backup.startBackup(list, root.selectedMode, passField.text)
                                }
                            }
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Backup History Timeline"

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                text: "Minimum 1 valid backup is always protected from deletion."
                                font.pixelSize: 11; color: NovaTheme.textMuted; Layout.fillWidth: true
                            }
                            NovaButton {
                                text: "Apply Retention (Keep " + backup.scheduleKeepCount + ")"
                                enabled: backup.serviceAvailable && backup.backups.length > 1
                                onClicked: backup.pruneBackups(backup.scheduleKeepCount, passField.text)
                            }
                        }

                        Text {
                            visible: backup.backups.length === 0
                            text: "No snapshots found at current destination."
                            font.pixelSize: 12; color: NovaTheme.textSecondary
                        }

                        Repeater {
                            model: backup.backups
                            delegate: Rectangle {
                                required property var modelData
                                Layout.fillWidth: true
                                implicitHeight: rowCol.implicitHeight + 12
                                radius: 6
                                color: "#10FFFFFF"
                                border.width: 1
                                border.color: "#1AFFFFFF"

                                ColumnLayout {
                                    id: rowCol
                                    anchors.fill: parent
                                    anchors.margins: 6
                                    spacing: 4

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            text: modelData.id + "  (" + modelData.mode + (modelData.encrypted ? " · Encrypted AES-256-GCM)" : " · Unencrypted SHA-256)")
                                            font.family: NovaTheme.fontFamilyMono; font.pixelSize: 12; font.weight: Font.Bold
                                            color: modelData.encrypted ? NovaTheme.textPrimary : "#F59E0B"
                                            Layout.fillWidth: true
                                        }
                                        StatusPill { label: modelData.status }
                                        StatusPill { label: modelData.integrityState }
                                    }

                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            text: modelData.fileCount + " file(s)  ·  " + modelData.totalBytes + " B logical  ·  " + modelData.storedNewBytes + " B new"
                                            font.family: NovaTheme.fontFamilyMono; font.pixelSize: 10; color: NovaTheme.textSecondary
                                            Layout.fillWidth: true
                                        }
                                        NovaButton {
                                            text: "Verify Integrity"
                                            enabled: backup.serviceAvailable && modelData.status === "Completed"
                                            onClicked: backup.verifyBackup(modelData.id, passField.text)
                                        }
                                        NovaButton {
                                            text: "Browse / Restore"
                                            enabled: backup.serviceAvailable && modelData.status === "Completed"
                                            onClicked: {
                                                backup.loadBackupFiles(modelData.id, passField.text)
                                                root.activeTab = 1
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }

                // TAB 1: RESTORE FILES & CONFLICT PREVIEW
                ColumnLayout {
                    visible: root.activeTab === 1
                    Layout.fillWidth: true
                    spacing: 14

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Restore Wizard (Snapshot: " + (backup.selectedBackupId || "Select from Timeline") + ")"

                        GridLayout {
                            Layout.fillWidth: true
                            columns: 2
                            columnSpacing: 12
                            rowSpacing: 8

                            Text { text: "Selected File/Dir Filter (empty = all)"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                            NovaTextField {
                                id: restoreFilterField
                                Layout.fillWidth: true
                                text: root.selectedRestoreRel
                                placeholderText: "docs/alpha.txt or leave empty for full snapshot"
                            }

                            Text { text: "Target Directory (empty = original path)"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                            NovaTextField {
                                id: restoreTargetField
                                Layout.fillWidth: true
                                placeholderText: "/home/user/Restored (leave blank for original paths)"
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            NovaSwitch {
                                checked: root.confirmOverwrite
                                onToggled: function(val) { root.confirmOverwrite = val }
                            }
                            Text {
                                text: "Confirm overwrite of existing files if conflicts exist"
                                font.pixelSize: 12; color: root.confirmOverwrite ? "#F59E0B" : NovaTheme.textSecondary
                            }

                            Item { Layout.fillWidth: true }

                            NovaButton {
                                text: "Preview Restore"
                                enabled: backup.serviceAvailable && backup.selectedBackupId.length > 0
                                onClicked: backup.previewRestore(backup.selectedBackupId, restoreFilterField.text, restoreTargetField.text, passField.text)
                            }
                            NovaButton {
                                text: "Restore Verified Files"
                                primary: true
                                enabled: backup.serviceAvailable && backup.selectedBackupId.length > 0 && !backup.busy
                                onClicked: backup.executeRestore(backup.selectedBackupId, restoreFilterField.text, restoreTargetField.text, passField.text, root.confirmOverwrite)
                            }
                        }

                        Text {
                            visible: backup.previewSummary.length > 0
                            Layout.fillWidth: true; wrapMode: Text.WordWrap
                            text: backup.previewSummary
                            font.pixelSize: 12
                            color: backup.hasPendingConflict ? "#F59E0B" : "#10B981"
                        }

                        Repeater {
                            model: backup.conflictList
                            delegate: Text {
                                required property string modelData
                                text: "Conflict: " + modelData
                                font.family: NovaTheme.fontFamilyMono; font.pixelSize: 10; color: "#EF4444"
                            }
                        }

                        Rectangle { Layout.fillWidth: true; height: 1; color: "#1FFFFFFF" }

                        Text {
                            text: "Backed-up Files (" + backup.backupFiles.length + " loaded — click a row to target)"
                            font.pixelSize: 12; font.weight: Font.DemiBold; color: NovaTheme.textPrimary
                        }

                        Repeater {
                            model: backup.backupFiles
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Text {
                                    text: "[" + modelData.kind + "] " + modelData.relPath
                                    font.family: NovaTheme.fontFamilyMono; font.pixelSize: 11; color: NovaTheme.textPrimary
                                    Layout.fillWidth: true; elide: Text.ElideRight
                                }
                                Text {
                                    text: modelData.size + " B"
                                    font.family: NovaTheme.fontFamilyMono; font.pixelSize: 10; color: NovaTheme.textMuted
                                }
                                NovaButton {
                                    text: "Select"
                                    implicitHeight: 24
                                    onClicked: root.selectedRestoreRel = modelData.relPath
                                }
                            }
                        }
                    }
                }

                // TAB 2: DESTINATIONS, SCHEDULE & POLKIT AUDIT
                ColumnLayout {
                    visible: root.activeTab === 2
                    Layout.fillWidth: true
                    spacing: 14

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Detected Backup Destinations"

                        Repeater {
                            model: backup.destinations
                            delegate: RowLayout {
                                required property var modelData
                                Layout.fillWidth: true
                                Text {
                                    text: modelData.label + " [" + modelData.kind + " · " + (modelData.fstype || "unknown") + "]"
                                    font.pixelSize: 12; color: NovaTheme.textPrimary; Layout.fillWidth: true; elide: Text.ElideRight
                                }
                                StatusPill { label: modelData.connected ? (modelData.writable ? "Completed" : "Interrupted") : "Disconnected" }
                                NovaButton {
                                    text: "Use"
                                    enabled: modelData.connected && modelData.writable
                                    onClicked: {
                                        destField.text = modelData.path
                                        backup.destPath = modelData.path
                                    }
                                }
                            }
                        }
                    }

                    NovaCard {
                        id: schedCard
                        Layout.fillWidth: true
                        heading: "Backup Schedule & Retention Policy"

                        property string freqSel: backup.scheduleFrequency
                        property bool autoDetSel: backup.scheduleAutoDetect
                        property bool pausedSel: backup.schedulePaused

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            Text { text: "Schedule:"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                            Repeater {
                                model: ["Manual", "Daily", "Weekly", "Custom"]
                                delegate: NovaButton {
                                    required property string modelData
                                    text: modelData
                                    primary: schedCard.freqSel === modelData
                                    onClicked: schedCard.freqSel = modelData
                                }
                            }
                            Item { Layout.fillWidth: true }
                            Text { text: "Keep:"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                            NovaTextField {
                                id: keepCountField
                                implicitWidth: 64
                                text: String(backup.scheduleKeepCount)
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12
                            NovaSwitch { checked: schedCard.autoDetSel; onToggled: function(v) { schedCard.autoDetSel = v } }
                            Text { text: "Auto-detect destinations"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                            NovaSwitch { checked: schedCard.pausedSel; onToggled: function(v) { schedCard.pausedSel = v } }
                            Text { text: "Pause scheduled runs"; font.pixelSize: 12; color: NovaTheme.textSecondary }
                            Item { Layout.fillWidth: true }
                            NovaButton {
                                text: "Save Schedule"
                                primary: true
                                onClicked: {
                                    var list = sourcesField.text.split(",").map(function(s) { return s.trim(); }).filter(function(s) { return s.length > 0; });
                                    var k = parseInt(keepCountField.text) || 5;
                                    backup.saveSchedule(schedCard.freqSel, 24, k, schedCard.autoDetSel, list, schedCard.pausedSel)
                                }
                            }
                        }

                        Text {
                            visible: backup.systemdPreview.length > 0
                            Layout.fillWidth: true; wrapMode: Text.WordWrap
                            text: "Generated User Timer Preview (not installed on host):\n" + backup.systemdPreview
                            font.family: NovaTheme.fontFamilyMono; font.pixelSize: 10; color: NovaTheme.textMuted
                        }
                    }

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "Polkit & Non-Secret Audit Log"
                        Text {
                            text: "Polkit: " + (backup.polkitSummary || "Unavailable")
                            font.family: NovaTheme.fontFamilyMono; font.pixelSize: 10; color: NovaTheme.textSecondary
                        }
                        Repeater {
                            model: backup.auditTrail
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

    Connections {
        target: backup
        function onRestorePreviewChanged() {
            if (!backup.hasPendingConflict) {
                root.confirmOverwrite = false
            }
        }
    }
}
