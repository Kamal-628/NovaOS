import QtQuick
import QtQuick.Layouts
import QtQuick.Dialogs
import Nova.DesignSystem
import Nova.AppKit

ColumnLayout {
    id: root
    Layout.fillWidth: true
    spacing: NovaTheme.spacingM

    property bool compactLayout: false

    readonly property var layoutModes: [
        { key: "fill", label: "Fill / Crop" },
        { key: "fit", label: "Fit" },
        { key: "stretch", label: "Stretch" },
        { key: "center", label: "Center" },
        { key: "tile", label: "Tile" }
    ]

    readonly property var solidPresets: [
        "#090E1A", "#0F172A", "#1E1B4B", "#0C4A6E", "#064E3B", "#312E81", "#1F2937", "#E2E8F0"
    ]

    readonly property var gradientPresets: [
        { label: "Aurora", start: "#0F172A", end: "#0EA5E9" },
        { label: "Indigo Dusk", start: "#1E1B4B", end: "#A855F7" },
        { label: "Deep Teal", start: "#042F2E", end: "#14B8A6" },
        { label: "Amber Dawn", start: "#1E293B", end: "#F59E0B" }
    ]

    readonly property var slideshowIntervals: [
        { key: "5m", label: "5 min" },
        { key: "15m", label: "15 min" },
        { key: "30m", label: "30 min" },
        { key: "1h", label: "1 hour" },
        { key: "daily", label: "Daily" }
    ]

    // Preview + Monitor Assignment Card
    NovaCard {
        Layout.fillWidth: true
        heading: "Desktop Wallpaper Preview"

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            // Scaled Live Wallpaper Preview
            Rectangle {
                id: previewBox
                Layout.preferredWidth: root.compactLayout ? 180 : 260
                Layout.preferredHeight: root.compactLayout ? 112 : 162
                radius: NovaTheme.cornerRadiusSmall
                clip: true
                border.width: 1
                border.color: NovaTheme.glassBorder
                color: novaWallpaperController.activeSolidColor

                Rectangle {
                    anchors.fill: parent
                    visible: novaWallpaperController.activeKind === "gradient"
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: novaWallpaperController.activeGradientStart }
                        GradientStop { position: 1.0; color: novaWallpaperController.activeGradientEnd }
                    }
                }

                Image {
                    anchors.fill: parent
                    visible: (novaWallpaperController.activeKind === "image"
                              || novaWallpaperController.activeKind === "dynamic")
                             && novaWallpaperController.activeResolvedSource.length > 0
                    source: novaWallpaperController.activeResolvedSource
                    fillMode: novaWallpaperController.activeLayoutMode === "fit" ? Image.PreserveAspectFit
                            : novaWallpaperController.activeLayoutMode === "stretch" ? Image.Stretch
                            : novaWallpaperController.activeLayoutMode === "center" ? Image.Pad
                            : novaWallpaperController.activeLayoutMode === "tile" ? Image.Tile
                            : Image.PreserveAspectCrop
                    horizontalAlignment: Image.AlignHCenter
                    verticalAlignment: Image.AlignVCenter
                    smooth: true
                    asynchronous: true
                }

                // Miniature floating shell bar & dock preview accent
                Rectangle {
                    anchors.top: parent.top
                    anchors.left: parent.left
                    anchors.right: parent.right
                    height: 12
                    color: NovaTheme.darkMode ? "#880F172A" : "#88FFFFFF"
                }
                Rectangle {
                    anchors.bottom: parent.bottom
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottomMargin: 6
                    width: parent.width * 0.48
                    height: 12
                    radius: 6
                    color: NovaTheme.glassFill
                    border.width: 0.5
                    border.color: NovaTheme.glassBorder
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: novaWallpaperController.activeKind === "dynamic"
                          ? "Dynamic Day/Night Wallpaper (06:00 Light / 18:00 Dark)"
                          : novaWallpaperController.activeKind === "solid"
                            ? "Solid Color (" + novaWallpaperController.activeSolidColor.toString().toUpperCase() + ")"
                            : novaWallpaperController.activeKind === "gradient"
                              ? "Gradient Background"
                              : ("Image: " + (novaWallpaperController.activeSource.split("/").pop() || "Default"))
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    color: NovaTheme.textPrimary
                    elide: Text.ElideRight
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: novaWallpaperController.layoutDescription
                    font.pixelSize: 11
                    color: NovaTheme.textSecondary
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    NovaButton {
                        objectName: "addWallpaperButton"
                        text: "+ Add Wallpaper..."
                        primary: true
                        implicitHeight: 28
                        onClicked: wallpaperPicker.openPicker()
                    }
                    NovaButton {
                        text: "Dynamic Aurora"
                        implicitHeight: 28
                        onClicked: novaWallpaperController.selectDynamicWallpaper()
                    }
                }

                Text {
                    visible: novaWallpaperController.statusMessage.length > 0 || novaWallpaperController.errorMessage.length > 0
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: novaWallpaperController.errorMessage.length > 0
                          ? novaWallpaperController.errorMessage
                          : ("✓ " + novaWallpaperController.statusMessage)
                    font.pixelSize: 11
                    color: novaWallpaperController.errorMessage.length > 0
                           ? NovaTheme.dangerColor : NovaTheme.accentColor
                }
            }
        }

        // Multi-monitor assignment selector
        RowLayout {
            Layout.fillWidth: true
            spacing: 10
            Text {
                Layout.fillWidth: true
                text: "Display Assignment"
                font.pixelSize: 12
                color: NovaTheme.textPrimary
            }
            NovaSegmentedControl {
                model: ["All Displays", "Per Display"]
                currentIndex: novaWallpaperController.assignmentMode === "per-display" ? 1 : 0
                onActivated: function(idx) {
                    novaWallpaperController.assignmentMode = (idx === 1) ? "per-display" : "all"
                }
            }
        }

        Flow {
            visible: novaWallpaperController.assignmentMode === "per-display"
                     && novaWallpaperController.monitors.length > 0
            Layout.fillWidth: true
            spacing: 6

            Repeater {
                model: novaWallpaperController.monitors
                delegate: NovaButton {
                    required property var modelData
                    readonly property bool isSelected:
                        novaWallpaperController.selectedMonitorKey === modelData.monitorKey
                    text: modelData.label + (modelData.primary ? " ★" : "")
                    primary: isSelected
                    implicitHeight: 26
                    onClicked: novaWallpaperController.selectedMonitorKey = modelData.monitorKey
                }
            }
        }

        // Layout Mode Selector
        Flow {
            Layout.fillWidth: true
            spacing: 6
            Text {
                text: "Layout:"
                font.pixelSize: 12
                color: NovaTheme.textSecondary
                height: 26
                verticalAlignment: Text.AlignVCenter
            }
            Repeater {
                model: root.layoutModes
                delegate: NovaButton {
                    required property var modelData
                    text: modelData.label
                    primary: novaWallpaperController.activeLayoutMode === modelData.key
                    implicitHeight: 26
                    onClicked: novaWallpaperController.activeLayoutMode = modelData.key
                }
            }
        }
    }

    // Built-in & Custom Wallpaper Gallery
    NovaCard {
        Layout.fillWidth: true
        heading: "Wallpaper Gallery (" + novaWallpaperController.galleryModel.count + ")"

        Item {
            visible: novaWallpaperController.galleryModel.count === 0
            Layout.fillWidth: true
            Layout.preferredHeight: 110

            Column {
                anchors.centerIn: parent
                spacing: 8
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "No wallpapers found in branding or custom folders."
                    font.pixelSize: 12
                    color: NovaTheme.textMuted
                }
                NovaButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: "Select Custom Wallpaper..."
                    primary: true
                    onClicked: wallpaperPicker.openPicker()
                }
            }
        }

        Grid {
            visible: novaWallpaperController.galleryModel.count > 0
            Layout.fillWidth: true
            columns: Math.max(2, Math.floor(width / 172))
            columnSpacing: 10
            rowSpacing: 10

            Repeater {
                model: novaWallpaperController.galleryModel
                delegate: Rectangle {
                    id: thumbCard
                    required property string wallpaperId
                    required property string title
                    required property string sourcePath
                    required property string previewSource
                    required property string kind
                    required property string formatLabel
                    required property bool custom

                    readonly property bool isSelected:
                        (kind === "dynamic" && novaWallpaperController.activeKind === "dynamic")
                        || (kind === "image"
                            && novaWallpaperController.activeKind === "image"
                            && novaWallpaperController.activeSource === sourcePath)

                    width: 162
                    height: 118
                    radius: NovaTheme.cornerRadiusSmall
                    color: NovaTheme.glassFill
                    border.width: isSelected ? 2 : 1
                    border.color: isSelected ? NovaTheme.accentColor : NovaTheme.glassBorder

                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 6
                        spacing: 4

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            radius: 6
                            clip: true
                            color: NovaTheme.backgroundSecondary

                            Image {
                                anchors.fill: parent
                                source: thumbCard.previewSource
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                                smooth: true
                            }

                            Rectangle {
                                anchors.top: parent.top
                                anchors.right: parent.right
                                anchors.margins: 4
                                visible: thumbCard.custom
                                width: 18; height: 18; radius: 9
                                color: "#B00F172A"
                                Text {
                                    anchors.centerIn: parent
                                    text: "×"
                                    font.pixelSize: 11
                                    color: "#FFFFFF"
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: novaWallpaperController.removeCustomWallpaper(thumbCard.sourcePath)
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text {
                                Layout.fillWidth: true
                                text: thumbCard.title
                                font.pixelSize: 11
                                font.weight: thumbCard.isSelected ? Font.DemiBold : Font.Normal
                                color: NovaTheme.textPrimary
                                elide: Text.ElideRight
                            }
                            Text {
                                text: thumbCard.formatLabel
                                font.pixelSize: 9
                                color: NovaTheme.textMuted
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        z: -1
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            if (thumbCard.kind === "dynamic") {
                                novaWallpaperController.selectDynamicWallpaper()
                            } else {
                                novaWallpaperController.selectImageWallpaper(thumbCard.sourcePath)
                            }
                        }
                    }
                }
            }
        }
    }

    // Solid Colors & Gradients
    NovaCard {
        Layout.fillWidth: true
        heading: "Solid Colors & Gradients"

        Flow {
            Layout.fillWidth: true
            spacing: 8
            Text {
                text: "Solid:"
                font.pixelSize: 12
                color: NovaTheme.textSecondary
                height: 24
                verticalAlignment: Text.AlignVCenter
            }
            Repeater {
                model: root.solidPresets
                delegate: Rectangle {
                    required property string modelData
                    readonly property bool selected:
                        novaWallpaperController.activeKind === "solid"
                        && novaWallpaperController.activeSolidColor.toString().toLowerCase() === modelData.toLowerCase()
                    width: 24; height: 24; radius: 12
                    color: modelData
                    border.width: selected ? 2.5 : 1
                    border.color: selected ? NovaTheme.accentColor : NovaTheme.glassBorder
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.PointingHandCursor
                        onClicked: novaWallpaperController.selectSolidColorHex(modelData)
                    }
                }
            }
            NovaButton {
                text: "Custom Color..."
                implicitHeight: 24
                onClicked: solidColorDialog.open()
            }
        }

        Flow {
            Layout.fillWidth: true
            spacing: 8
            Text {
                text: "Gradients:"
                font.pixelSize: 12
                color: NovaTheme.textSecondary
                height: 26
                verticalAlignment: Text.AlignVCenter
            }
            Repeater {
                model: root.gradientPresets
                delegate: NovaButton {
                    required property var modelData
                    text: modelData.label
                    primary: novaWallpaperController.activeKind === "gradient"
                             && novaWallpaperController.activeGradientStart.toString().toLowerCase() === modelData.start.toLowerCase()
                             && novaWallpaperController.activeGradientEnd.toString().toLowerCase() === modelData.end.toLowerCase()
                    implicitHeight: 26
                    onClicked: novaWallpaperController.selectGradientHex(modelData.start, modelData.end)
                }
            }
        }
    }

    // Slideshow Card
    NovaCard {
        Layout.fillWidth: true
        heading: "Slideshow"

        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: "Automatically cycle gallery wallpapers"
                font.pixelSize: 13
                color: NovaTheme.textPrimary
            }
            NovaSwitch {
                checked: novaWallpaperController.slideshowEnabled
                onToggled: function(val) {
                    novaWallpaperController.setSlideshowEnabled(val)
                }
            }
        }

        Flow {
            Layout.fillWidth: true
            enabled: novaWallpaperController.slideshowEnabled
            opacity: enabled ? 1.0 : 0.5
            spacing: 6

            Text {
                text: "Interval:"
                font.pixelSize: 12
                color: NovaTheme.textSecondary
                height: 26
                verticalAlignment: Text.AlignVCenter
            }

            Repeater {
                model: root.slideshowIntervals
                delegate: NovaButton {
                    required property var modelData
                    text: modelData.label
                    primary: novaWallpaperController.slideshowInterval === modelData.key
                    implicitHeight: 26
                    onClicked: novaWallpaperController.setSlideshowInterval(modelData.key)
                }
            }

            NovaButton {
                text: "Next Wallpaper Now"
                implicitHeight: 26
                onClicked: novaWallpaperController.advanceSlideNow()
            }
        }
    }

    NovaFileDialog {
        id: wallpaperPicker
        title: "Choose Custom Wallpaper"
        nameFilters: [
            "Supported Images (*.png *.jpg *.jpeg *.webp *.svg)",
            "All files (*)"
        ]
        onFileSelected: function(localPath) {
            novaWallpaperController.addCustomWallpaper(localPath)
        }
    }

    ColorDialog {
        id: solidColorDialog
        title: "Select Desktop Background Color"
        selectedColor: novaWallpaperController.activeSolidColor
        onAccepted: novaWallpaperController.setActiveSolidColor(selectedColor)
    }
}
