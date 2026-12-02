import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Nova.DesignSystem
import Nova.AppKit

NovaAppWindow {
    id: root
    width: 1080
    height: 760
    minimumWidth: 780
    minimumHeight: 540
    title: "Nova Performance Center"
    frameTitle: "Performance Center"
    frameSubtitle: perf.cpuModel

    readonly property var pollOptions: [
        { label: "1s", ms: 1000 },
        { label: "1.5s", ms: 1500 },
        { label: "3s", ms: 3000 },
        { label: "5s", ms: 5000 }
    ]

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        NovaToolbar {
            Text {
                text: "Overview"
                font.family: NovaTheme.fontFamilySans
                font.pixelSize: 14
                font.weight: Font.Bold
                color: NovaTheme.textPrimary
            }

            Text {
                text: "·  Load " + (perf.loadAvg || "—") + "  ·  Uptime " + (perf.uptimeText || "—")
                font.family: NovaTheme.fontFamilyMono
                font.pixelSize: 11
                color: NovaTheme.textSecondary
            }

            Item { Layout.fillWidth: true }

            Text { text: "Live"; font.pixelSize: 12; color: NovaTheme.textSecondary }
            NovaSwitch {
                checked: perf.autoRefresh
                onToggled: function(val) { perf.setAutoRefresh(val) }
            }

            Row {
                spacing: 4
                Repeater {
                    model: root.pollOptions
                    delegate: NovaButton {
                        required property var modelData
                        text: modelData.label
                        implicitWidth: 44
                        implicitHeight: 28
                        primary: perf.pollIntervalMs === modelData.ms
                        onClicked: perf.setPollIntervalMs(modelData.ms)
                    }
                }
            }

            NovaButton {
                text: perf.busy ? "Sampling..." : "Refresh"
                primary: true
                enabled: !perf.busy
                onClicked: perf.refreshNow()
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

                // Service Unavailable / Error / Polkit Banner
                Rectangle {
                    visible: !perf.serviceAvailable || perf.lastError.length > 0 || perf.actionStatus.length > 0
                    Layout.fillWidth: true
                    implicitHeight: alertTxt.implicitHeight + 16
                    radius: 8
                    color: (!perf.serviceAvailable || perf.lastError.length > 0) ? "#28EF4444" : "#2210B981"
                    border.width: 1
                    border.color: (!perf.serviceAvailable || perf.lastError.length > 0) ? "#EF4444" : "#10B981"

                    Text {
                        id: alertTxt
                        anchors.fill: parent
                        anchors.margins: 8
                        wrapMode: Text.WordWrap
                        text: perf.lastError.length > 0 ? perf.lastError : perf.actionStatus
                        font.pixelSize: 12
                        color: NovaTheme.textPrimary
                    }
                }

                // 1. Performance Profile Control Card
                NovaCard {
                    Layout.fillWidth: true
                    heading: "Performance Profile"

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 12

                        Column {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                text: "Active Profile: " + perf.currentProfile
                                font.pixelSize: 14; font.weight: Font.Bold; color: NovaTheme.textPrimary
                            }
                            Text {
                                text: "Backend: " + (perf.profileService || "Unknown")
                                font.pixelSize: 12; color: NovaTheme.textSecondary
                            }
                        }

                        Row {
                            spacing: 6
                            Repeater {
                                model: ["Balanced", "Performance", "Power Saver", "Custom"]
                                delegate: NovaButton {
                                    required property string modelData
                                    text: modelData
                                    primary: perf.currentProfile === modelData
                                    enabled: perf.serviceAvailable
                                    onClicked: perf.setProfile(modelData)
                                }
                            }
                        }
                    }

                    Text {
                        visible: perf.profileConflictWarning.length > 0
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: "Notice: " + perf.profileConflictWarning
                        font.pixelSize: 11; color: "#F59E0B"
                    }

                    Text {
                        visible: perf.customProfileNote.length > 0
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: perf.customProfileNote
                        font.pixelSize: 11; color: NovaTheme.textMuted
                    }
                }

                // 2. CPU Utilization, Per-Core Activity, Thermals & Power
                NovaCard {
                    Layout.fillWidth: true
                    heading: "CPU  ·  " + perf.cpuModel + " (" + perf.logicalCores + " threads)"

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 16

                        MetricHistoryGraph {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 112
                            values: perf.cpuHistory
                            strokeColor: "#0EA5E9"
                        }

                        Column {
                            Layout.preferredWidth: 230
                            spacing: 6
                            Text {
                                text: perf.cpuUsagePct.toFixed(1) + "%"
                                font.family: NovaTheme.fontFamilyMono
                                font.pixelSize: 28
                                font.weight: Font.Bold
                                color: NovaTheme.textPrimary
                            }
                            Text {
                                text: "Load: " + (perf.loadAvg || "—")
                                font.family: NovaTheme.fontFamilyMono
                                font.pixelSize: 12
                                color: NovaTheme.textSecondary
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: "Power: " + perf.powerText
                                font.pixelSize: 11
                                color: perf.powerKind === "available" ? NovaTheme.textPrimary : NovaTheme.textMuted
                            }
                        }
                    }

                    // Per-Core Grid
                    GridLayout {
                        Layout.fillWidth: true
                        columns: root.width > 980 ? 4 : 2
                        columnSpacing: 10
                        rowSpacing: 8

                        Repeater {
                            model: perf.cores
                            delegate: NovaGlassSurface {
                                required property var modelData
                                Layout.fillWidth: true
                                Layout.preferredHeight: 54
                                cornerRadius: NovaTheme.cornerRadiusSmall

                                ColumnLayout {
                                    anchors.fill: parent
                                    anchors.margins: 8
                                    spacing: 4
                                    RowLayout {
                                        Layout.fillWidth: true
                                        Text {
                                            text: "Core " + modelData.id
                                            font.pixelSize: 12; font.weight: Font.DemiBold; color: NovaTheme.textPrimary
                                        }
                                        Item { Layout.fillWidth: true }
                                        Text {
                                            text: Number(modelData.utilizationPct).toFixed(0) + "% · " + modelData.freqText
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
                                            width: parent.width * Math.max(0.02, Math.min(1.0, Number(modelData.utilizationPct) / 100.0))
                                            color: NovaTheme.accentColor
                                        }
                                    }
                                }
                            }
                        }
                    }

                    // Thermal Zones & Hwmon
                    Text {
                        text: "Thermal Sensors"
                        font.pixelSize: 12; font.weight: Font.DemiBold; color: NovaTheme.textPrimary
                    }
                    Text {
                        visible: perf.thermals.length === 0
                        text: "Thermal sensors unavailable or unexposed on this hardware."
                        font.pixelSize: 11; color: NovaTheme.textMuted
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        Repeater {
                            model: perf.thermals
                            delegate: NovaGlassSurface {
                                required property var modelData
                                width: thermalLbl.implicitWidth + 20
                                height: 28
                                cornerRadius: 7
                                Text {
                                    id: thermalLbl
                                    anchors.centerIn: parent
                                    text: modelData.name + ": " + Number(modelData.tempC).toFixed(1) + " °C"
                                    font.family: NovaTheme.fontFamilyMono
                                    font.pixelSize: 11
                                    color: Number(modelData.tempC) >= 85 ? "#EF4444" : NovaTheme.textPrimary
                                }
                            }
                        }
                    }
                }

                // 3. Memory, Swap, ZRAM & PSI Pressure
                NovaCard {
                    Layout.fillWidth: true
                    heading: "Memory, ZRAM & Pressure (PSI)"

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 16

                        MetricHistoryGraph {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 96
                            values: perf.memHistory
                            strokeColor: "#10B981"
                        }

                        Column {
                            Layout.preferredWidth: 320
                            spacing: 6
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: perf.memorySummary
                                font.pixelSize: 12; font.weight: Font.DemiBold; color: NovaTheme.textPrimary
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: "Swap: " + perf.swapSummary
                                font.pixelSize: 12; color: NovaTheme.textSecondary
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.WordWrap
                                text: "ZRAM: " + perf.zramSummary
                                font.family: NovaTheme.fontFamilyMono
                                font.pixelSize: 11; color: NovaTheme.textMuted
                            }
                        }
                    }

                    NovaGlassSurface {
                        Layout.fillWidth: true
                        Layout.preferredHeight: psiCol.implicitHeight + 16
                        cornerRadius: NovaTheme.cornerRadiusSmall

                        ColumnLayout {
                            id: psiCol
                            anchors.fill: parent
                            anchors.margins: 10
                            spacing: 4
                            RowLayout {
                                Layout.fillWidth: true
                                Text {
                                    text: "Memory Pressure: " + (perf.psiLevel || "Unavailable")
                                    font.pixelSize: 12; font.weight: Font.Bold
                                    color: perf.psiLevel === "Critical" ? "#EF4444"
                                           : (perf.psiLevel === "Elevated" ? "#F59E0B" : "#10B981")
                                }
                                Item { Layout.fillWidth: true }
                                Text {
                                    text: perf.psiStats
                                    font.family: NovaTheme.fontFamilyMono
                                    font.pixelSize: 11; color: NovaTheme.textSecondary
                                }
                            }
                            Text {
                                Layout.fillWidth: true
                                wrapMode: Text.WordWrap
                                text: perf.psiExplanation + " " + perf.psiRecommendation
                                font.pixelSize: 11; color: NovaTheme.textSecondary
                            }
                        }
                    }
                }

                // 4. GPU & Hybrid Graphics + Disk Activity Side-by-Side
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 14

                    NovaCard {
                        Layout.fillWidth: true
                        heading: "GPU & Graphics (" + (perf.hybridGraphics ? "Hybrid" : "Standard") + ")"

                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: perf.offloadSummary
                            font.pixelSize: 11; color: NovaTheme.textSecondary
                        }

                        Text {
                            Layout.fillWidth: true
                            text: "NVIDIA Driver: " + (perf.nvidiaDriverPresent ? "Active" : "Not active")
                                  + "  ·  NVML: " + (perf.nvmlPresent ? "Present" : "Not present")
                            font.pixelSize: 11; color: NovaTheme.textMuted
                        }

                        Repeater {
                            model: perf.gpuDevices
                            delegate: NovaGlassSurface {
                                required property var modelData
                                Layout.fillWidth: true
                                Layout.preferredHeight: gpuCol.implicitHeight + 16
                                cornerRadius: NovaTheme.cornerRadiusSmall

                                ColumnLayout {
                                    id: gpuCol
                                    anchors.fill: parent
                                    anchors.margins: 10
                                    spacing: 3
                                    Text {
                                        text: modelData.vendor + " · " + modelData.model
                                              + " (" + (modelData.deviceKind || "GPU") + " · " + modelData.card + " / " + modelData.driver + ")"
                                        font.pixelSize: 12; font.weight: Font.Bold; color: NovaTheme.textPrimary
                                    }
                                    Text {
                                        text: "Util: " + modelData.utilText
                                              + "  ·  Temp: " + modelData.tempText
                                              + "  ·  VRAM: " + modelData.vramText
                                              + "  ·  Clock: " + modelData.freqText
                                              + "  ·  Power: " + modelData.powerText
                                        font.family: NovaTheme.fontFamilyMono
                                        font.pixelSize: 11; color: NovaTheme.textSecondary
                                        wrapMode: Text.WordWrap
                                        Layout.fillWidth: true
                                    }
                                    Text {
                                        text: modelData.status
                                        font.pixelSize: 11; color: NovaTheme.textMuted
                                        wrapMode: Text.WordWrap
                                        Layout.fillWidth: true
                                    }
                                }
                            }
                        }
                    }

                    NovaCard {
                        Layout.preferredWidth: 340
                        heading: "Disk & Storage Activity"

                        Text { text: "Read:  " + perf.diskReadText; font.family: NovaTheme.fontFamilyMono; font.pixelSize: 13; color: NovaTheme.textPrimary }
                        Text { text: "Write: " + perf.diskWriteText; font.family: NovaTheme.fontFamilyMono; font.pixelSize: 13; color: NovaTheme.textPrimary }
                        Text { text: "Block Devices: " + perf.diskDevicesText; font.pixelSize: 12; color: NovaTheme.textSecondary }
                        Text {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: perf.diskCapacityText || "Root filesystem capacity queried via QStorageInfo"
                            font.pixelSize: 12; color: NovaTheme.textSecondary
                        }
                        Rectangle {
                            Layout.fillWidth: true
                            height: 6; radius: 3
                            color: NovaTheme.glassBorder
                            Rectangle {
                                height: parent.height; radius: parent.radius
                                width: parent.width * Math.max(0.02, Math.min(1.0, perf.diskUsedRatio))
                                color: NovaTheme.accentColor
                            }
                        }
                    }
                }

                Item { Layout.preferredHeight: 14 }
            }
        }
    }
}
