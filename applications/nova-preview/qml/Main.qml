import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem
import Nova.AppKit

NovaAppWindow {
    id: root
    width: 900
    height: 620
    minimumWidth: 600
    minimumHeight: 420
    title: "Nova Preview"
    frameTitle: "Preview — " + preview.fileName
    frameSubtitle: preview.metadata.mimeType || ""

    property bool showMetadata: true

    Shortcut { sequence: "Ctrl+O"; onActivated: filePicker.openPicker() }
    Shortcut { sequence: "Left"; onActivated: preview.previousPage() }
    Shortcut { sequence: "Right"; onActivated: preview.nextPage() }
    Shortcut { sequence: "Ctrl+="; onActivated: preview.zoomIn() }
    Shortcut { sequence: "Ctrl+-"; onActivated: preview.zoomOut() }
    Shortcut { sequence: "Ctrl+0"; onActivated: preview.resetZoom() }

    NovaFileDialog {
        id: filePicker
        title: "Open File to Preview"
        onFileSelected: function(localPath) { preview.openFile(localPath) }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        NovaToolbar {
            NovaButton { text: "Open File..."; primary: true; onClicked: filePicker.openPicker() }

            Row {
                visible: preview.previewMode === "pdf"
                spacing: 6
                NovaButton { text: "◀ Prev"; enabledState: preview.currentPage > 1; onClicked: preview.previousPage() }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Page " + preview.currentPage + " / " + preview.pageCount
                    font.family: NovaTheme.fontFamilyMono
                    font.pixelSize: 12
                    color: NovaTheme.textPrimary
                }
                NovaButton { text: "Next ▶"; enabledState: preview.currentPage < preview.pageCount; onClicked: preview.nextPage() }
            }

            Row {
                visible: preview.previewMode === "image" || preview.previewMode === "pdf" || preview.previewMode === "text"
                spacing: 6
                NovaButton { text: "−"; implicitWidth: 32; onClicked: preview.zoomOut() }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: Math.round(preview.zoomFactor * 100) + "%"
                    font.family: NovaTheme.fontFamilyMono
                    font.pixelSize: 12
                    color: NovaTheme.textSecondary
                }
                NovaButton { text: "+"; implicitWidth: 32; onClicked: preview.zoomIn() }
                NovaButton { text: "100%"; implicitWidth: 52; onClicked: preview.resetZoom() }
            }

            Item { Layout.fillWidth: true }

            NovaButton {
                text: root.showMetadata ? "Hide Info" : "Show Info"
                onClicked: root.showMetadata = !root.showMetadata
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 12
            spacing: 12

            NovaGlassSurface {
                Layout.fillWidth: true
                Layout.fillHeight: true
                cornerRadius: NovaTheme.cornerRadiusMedium

                // Empty State
                Column {
                    visible: preview.previewMode === "empty"
                    anchors.centerIn: parent
                    spacing: 12
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "No File Opened"
                        font.pixelSize: 18; font.weight: Font.Bold; color: NovaTheme.textPrimary
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Supports Images (PNG/JPG/SVG/WebP), PDF Documents, and Text/Code files."
                        font.pixelSize: 12; color: NovaTheme.textMuted
                    }
                    NovaButton {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: "Choose File..."
                        primary: true
                        onClicked: filePicker.openPicker()
                    }
                }

                // Image / PDF Rendered Page Viewer
                Flickable {
                    visible: preview.previewMode === "image" || preview.previewMode === "pdf"
                    anchors.fill: parent
                    anchors.margins: 10
                    clip: true
                    contentWidth: Math.max(width, imgItem.implicitWidth * preview.zoomFactor)
                    contentHeight: Math.max(height, imgItem.implicitHeight * preview.zoomFactor)

                    Image {
                        id: imgItem
                        anchors.centerIn: parent
                        width: implicitWidth > 0 ? implicitWidth * preview.zoomFactor : parent.width
                        height: implicitHeight > 0 ? implicitHeight * preview.zoomFactor : parent.height
                        source: preview.imageSourceUrl
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                    }
                }

                // Text / Code Viewer
                Flickable {
                    visible: preview.previewMode === "text"
                    anchors.fill: parent
                    anchors.margins: 12
                    clip: true
                    contentWidth: width
                    contentHeight: txtEdit.implicitHeight

                    TextEdit {
                        id: txtEdit
                        width: parent.width
                        readOnly: true
                        selectByMouse: true
                        wrapMode: TextEdit.Wrap
                        text: preview.textContent
                        font.family: NovaTheme.fontFamilyMono
                        font.pixelSize: Math.round(13 * preview.zoomFactor)
                        color: NovaTheme.textPrimary
                        selectionColor: NovaTheme.accentColor
                    }
                }

                // Explicit Unsupported Format Banner
                Column {
                    visible: preview.previewMode === "unsupported"
                    anchors.centerIn: parent
                    spacing: 8
                    width: Math.min(parent.width - 40, 440)
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: "Unsupported Format"
                        font.pixelSize: 16; font.weight: Font.Bold; color: NovaTheme.textPrimary
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        text: preview.statusMessage
                        font.pixelSize: 12; color: NovaTheme.textSecondary
                    }
                }
            }

            // Metadata Panel
            NovaCard {
                visible: root.showMetadata
                Layout.preferredWidth: 235
                Layout.fillHeight: true
                heading: "File Metadata"

                Text { text: "Name: " + (preview.metadata.name || "-"); font.pixelSize: 12; color: NovaTheme.textPrimary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                Text { text: "MIME: " + (preview.metadata.mimeType || "-"); font.family: NovaTheme.fontFamilyMono; font.pixelSize: 11; color: NovaTheme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                Text { visible: preview.metadata.dimensions !== undefined; text: "Dimensions: " + preview.metadata.dimensions; font.pixelSize: 12; color: NovaTheme.textSecondary }
                Text { visible: preview.metadata.pages !== undefined; text: "Pages: " + preview.metadata.pages; font.pixelSize: 12; color: NovaTheme.textSecondary }
                Text { visible: preview.metadata.lines !== undefined; text: "Lines: " + preview.metadata.lines; font.pixelSize: 12; color: NovaTheme.textSecondary }
                Text { text: "Size: " + (preview.metadata.sizeBytes !== undefined ? preview.metadata.sizeBytes + " bytes" : "-"); font.pixelSize: 12; color: NovaTheme.textSecondary }
                Text { text: "Modified: " + (preview.metadata.modified || "-"); font.pixelSize: 11; color: NovaTheme.textMuted; wrapMode: Text.WordWrap; Layout.fillWidth: true }
            }
        }
    }
}
