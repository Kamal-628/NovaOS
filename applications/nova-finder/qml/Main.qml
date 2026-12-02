import QtQuick
import QtQuick.Layouts
import Nova.DesignSystem
import Nova.AppKit

NovaAppWindow {
    id: root
    width: 1020
    height: 660
    minimumWidth: 740
    minimumHeight: 480
    title: "Nova Finder"
    frameTitle: "Files"
    frameSubtitle: finder.currentPath

    property bool showInspector: false
    property var inspectedProps: ({})
    property string promptMode: ""   // "mkdir" | "mkfile" | "rename"
    property string pendingDeletePath: ""

    Shortcut { sequence: "Ctrl+H"; onActivated: finder.showHidden = !finder.showHidden }
    Shortcut { sequence: "Ctrl+F"; onActivated: searchBox.forceActiveFocus() }
    Shortcut { sequence: "Backspace"; onActivated: finder.goUp() }
    Shortcut { sequence: "Space"; onActivated: if (finder.selectedPath.length > 0) finder.previewFile(finder.selectedPath) }
    Shortcut { sequence: "Ctrl+C"; onActivated: if (finder.selectedPath.length > 0) finder.copyToClipboard(finder.selectedPath, false) }
    Shortcut { sequence: "Ctrl+X"; onActivated: if (finder.selectedPath.length > 0) finder.copyToClipboard(finder.selectedPath, true) }
    Shortcut { sequence: "Ctrl+V"; onActivated: finder.pasteIntoCurrentDir() }
    Shortcut { sequence: "Delete"; onActivated: if (finder.selectedPath.length > 0) finder.moveToTrash(finder.selectedPath) }
    Shortcut {
        sequence: "F2"
        onActivated: {
            if (finder.selectedPath.length > 0) {
                root.promptMode = "rename"
                const parts = finder.selectedPath.split("/")
                promptInput.text = parts[parts.length - 1]
                promptOverlay.visible = true
                promptInput.forceActiveFocus()
            }
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        NovaToolbar {
            NovaButton { text: "◀"; implicitWidth: 34; enabledState: finder.canGoBack; onClicked: finder.goBack() }
            NovaButton { text: "▶"; implicitWidth: 34; enabledState: finder.canGoForward; onClicked: finder.goForward() }
            NovaButton { text: "▲"; implicitWidth: 34; onClicked: finder.goUp() }

            NovaSegmentedControl {
                model: ["List", "Grid", "Columns"]
                currentIndex: finder.viewMode === "list" ? 0 : (finder.viewMode === "grid" ? 1 : 2)
                onActivated: function(idx) {
                    finder.viewMode = (idx === 0 ? "list" : (idx === 1 ? "grid" : "column"))
                }
            }

            NovaButton {
                text: "+ Folder"
                onClicked: {
                    root.promptMode = "mkdir"
                    promptInput.text = "New Folder"
                    promptOverlay.visible = true
                    promptInput.forceActiveFocus()
                }
            }

            NovaButton {
                text: "Quick Look"
                enabledState: finder.selectedPath.length > 0
                onClicked: finder.previewFile(finder.selectedPath)
            }

            NovaButton {
                text: finder.showHidden ? "Hidden: On" : "Hidden: Off"
                onClicked: finder.showHidden = !finder.showHidden
            }

            Item { Layout.fillWidth: true }

            NovaTextField {
                id: searchBox
                Layout.preferredWidth: 220
                placeholderText: "Search folder..."
                onTextChanged: finder.searchQuery = text
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.margins: 12
            spacing: 12

            // Sidebar: Favorites + Mounted Volumes
            NovaGlassSurface {
                Layout.preferredWidth: 210
                Layout.fillHeight: true
                cornerRadius: NovaTheme.cornerRadiusMedium

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 10
                    spacing: 8

                    Text { text: "Favorites"; font.pixelSize: 11; font.weight: Font.Bold; color: NovaTheme.textMuted }

                    Repeater {
                        model: finder.quickLocations()
                        delegate: Rectangle {
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.preferredHeight: 30
                            radius: NovaTheme.cornerRadiusSmall
                            color: finder.currentPath === modelData.path ? NovaTheme.accentColor : (favMa.containsMouse ? NovaTheme.glassHighlight : "transparent")
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                anchors.left: parent.left
                                anchors.leftMargin: 10
                                text: modelData.label
                                font.pixelSize: 12
                                color: finder.currentPath === modelData.path ? "#FFFFFF" : NovaTheme.textPrimary
                            }
                            MouseArea {
                                id: favMa
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: finder.navigateTo(modelData.path)
                            }
                        }
                    }

                    Text {
                        text: "Volumes"
                        font.pixelSize: 11; font.weight: Font.Bold; color: NovaTheme.textMuted
                        Layout.topMargin: 8
                    }

                    ListView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 4
                        model: finder.mountedVolumes
                        delegate: RowLayout {
                            required property var modelData
                            width: ListView.view.width
                            height: 28
                            Rectangle {
                                Layout.fillWidth: true
                                Layout.fillHeight: true
                                radius: 6
                                color: finder.currentPath === modelData.rootPath ? NovaTheme.accentColor : "transparent"
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    anchors.left: parent.left
                                    anchors.right: parent.right
                                    anchors.margins: 8
                                    text: modelData.name + " (" + modelData.fsType + ")"
                                    font.pixelSize: 11
                                    color: finder.currentPath === modelData.rootPath ? "#FFFFFF" : NovaTheme.textSecondary
                                    elide: Text.ElideRight
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: finder.navigateTo(modelData.rootPath)
                                }
                            }
                            NovaButton {
                                visible: modelData.removable === true
                                text: "⏏"
                                implicitWidth: 26
                                implicitHeight: 24
                                onClicked: finder.unmountVolume(modelData.rootPath)
                            }
                        }
                    }
                }
            }

            // Main File View Area
            NovaGlassSurface {
                Layout.fillWidth: true
                Layout.fillHeight: true
                cornerRadius: NovaTheme.cornerRadiusMedium

                // LIST VIEW
                ListView {
                    anchors.fill: parent
                    anchors.margins: 8
                    visible: finder.viewMode === "list"
                    clip: true
                    spacing: 2
                    model: finder.model

                    delegate: Rectangle {
                        id: listRow
                        required property string fileName
                        required property string filePath
                        required property bool isDir
                        required property string sizeText
                        required property string modifiedText
                        required property string permissionsText

                        width: ListView.view.width
                        height: 32
                        radius: 7
                        color: finder.selectedPath === filePath
                               ? NovaTheme.accentColor
                               : (rowMa.containsMouse ? NovaTheme.glassHighlight : "transparent")

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 10
                            anchors.rightMargin: 10
                            spacing: 10

                            Text {
                                text: listRow.isDir ? "📁" : "📄"
                                font.pixelSize: 13
                            }
                            Text {
                                Layout.fillWidth: true
                                text: listRow.fileName
                                font.pixelSize: 13
                                color: finder.selectedPath === listRow.filePath ? "#FFFFFF" : NovaTheme.textPrimary
                                elide: Text.ElideRight
                            }
                            Text {
                                Layout.preferredWidth: 90
                                horizontalAlignment: Text.AlignRight
                                text: listRow.sizeText
                                font.family: NovaTheme.fontFamilyMono
                                font.pixelSize: 11
                                color: finder.selectedPath === listRow.filePath ? "#E2E8F0" : NovaTheme.textMuted
                            }
                            Text {
                                Layout.preferredWidth: 120
                                horizontalAlignment: Text.AlignRight
                                text: listRow.modifiedText
                                font.family: NovaTheme.fontFamilyMono
                                font.pixelSize: 11
                                color: finder.selectedPath === listRow.filePath ? "#E2E8F0" : NovaTheme.textMuted
                            }
                        }

                        MouseArea {
                            id: rowMa
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: function(mouse) {
                                finder.selectedPath = listRow.filePath
                                if (mouse.button === Qt.RightButton) {
                                    const pt = listRow.mapToItem(root.contentItem, mouse.x, mouse.y)
                                    fileCtxMenu.showAt(pt.x, pt.y, root.buildContextMenu(listRow.filePath, listRow.isDir))
                                }
                            }
                            onDoubleClicked: {
                                if (listRow.isDir) {
                                    finder.navigateTo(listRow.filePath)
                                } else {
                                    finder.previewFile(listRow.filePath)
                                }
                            }
                        }
                    }
                }

                // GRID VIEW
                GridView {
                    anchors.fill: parent
                    anchors.margins: 12
                    visible: finder.viewMode === "grid"
                    clip: true
                    cellWidth: 122
                    cellHeight: 104
                    model: finder.model

                    delegate: Rectangle {
                        id: gridCell
                        required property string fileName
                        required property string filePath
                        required property bool isDir

                        width: 114
                        height: 96
                        radius: 10
                        color: finder.selectedPath === filePath
                               ? NovaTheme.accentColor
                               : (gridMa.containsMouse ? NovaTheme.glassHighlight : "transparent")

                        Column {
                            anchors.centerIn: parent
                            spacing: 6
                            Text {
                                anchors.horizontalCenter: parent.horizontalCenter
                                text: gridCell.isDir ? "📁" : "📄"
                                font.pixelSize: 28
                            }
                            Text {
                                width: 100
                                horizontalAlignment: Text.AlignHCenter
                                text: gridCell.fileName
                                font.pixelSize: 11
                                color: finder.selectedPath === gridCell.filePath ? "#FFFFFF" : NovaTheme.textPrimary
                                elide: Text.ElideRight
                            }
                        }

                        MouseArea {
                            id: gridMa
                            anchors.fill: parent
                            hoverEnabled: true
                            acceptedButtons: Qt.LeftButton | Qt.RightButton
                            onClicked: function(mouse) {
                                finder.selectedPath = gridCell.filePath
                                if (mouse.button === Qt.RightButton) {
                                    const pt = gridCell.mapToItem(root.contentItem, mouse.x, mouse.y)
                                    fileCtxMenu.showAt(pt.x, pt.y, root.buildContextMenu(gridCell.filePath, gridCell.isDir))
                                }
                            }
                            onDoubleClicked: {
                                if (gridCell.isDir) finder.navigateTo(gridCell.filePath)
                                else finder.previewFile(gridCell.filePath)
                            }
                        }
                    }
                }

                // COLUMN (MILLER) VIEW
                RowLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    visible: finder.viewMode === "column"
                    spacing: 6

                    Repeater {
                        model: finder.columnPanes
                        delegate: NovaGlassSurface {
                            required property var modelData
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            cornerRadius: 8

                            ColumnLayout {
                                anchors.fill: parent
                                anchors.margins: 6
                                spacing: 4
                                Text {
                                    text: modelData.title
                                    font.pixelSize: 11; font.weight: Font.Bold; color: NovaTheme.textMuted
                                }
                                ListView {
                                    Layout.fillWidth: true
                                    Layout.fillHeight: true
                                    clip: true
                                    model: modelData.items
                                    delegate: Rectangle {
                                        required property var modelData
                                        width: ListView.view.width
                                        height: 26
                                        radius: 5
                                        color: finder.selectedPath === modelData.filePath || finder.currentPath === modelData.filePath
                                               ? NovaTheme.accentColor : "transparent"
                                        Text {
                                            anchors.verticalCenter: parent.verticalCenter
                                            anchors.left: parent.left; anchors.right: parent.right; anchors.margins: 8
                                            text: (modelData.isDir ? "📁 " : "📄 ") + modelData.name
                                            font.pixelSize: 12
                                            color: (finder.selectedPath === modelData.filePath || finder.currentPath === modelData.filePath)
                                                   ? "#FFFFFF" : NovaTheme.textPrimary
                                            elide: Text.ElideRight
                                        }
                                        MouseArea {
                                            anchors.fill: parent
                                            onClicked: {
                                                finder.selectedPath = modelData.filePath
                                                if (modelData.isDir) finder.navigateTo(modelData.filePath)
                                            }
                                            onDoubleClicked: if (!modelData.isDir) finder.previewFile(modelData.filePath)
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Properties Inspector Drawer
            NovaCard {
                visible: root.showInspector
                Layout.preferredWidth: 230
                Layout.fillHeight: true
                heading: "Properties"

                Text { text: root.inspectedProps.name || "No Selection"; font.pixelSize: 13; font.weight: Font.DemiBold; color: NovaTheme.textPrimary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                Text { text: "Type: " + (root.inspectedProps.mimeType || "-"); font.pixelSize: 11; color: NovaTheme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                Text { text: "Size: " + (root.inspectedProps.sizeText || "-"); font.pixelSize: 11; color: NovaTheme.textSecondary }
                Text { text: "Permissions: " + (root.inspectedProps.permissions || "-"); font.family: NovaTheme.fontFamilyMono; font.pixelSize: 11; color: NovaTheme.textSecondary }
                Text { text: "Owner: " + (root.inspectedProps.owner || "-"); font.pixelSize: 11; color: NovaTheme.textSecondary }
                Text { text: "Modified: " + (root.inspectedProps.modified || "-"); font.pixelSize: 11; color: NovaTheme.textSecondary; wrapMode: Text.WordWrap; Layout.fillWidth: true }
                NovaButton { text: "Close Inspector"; onClicked: root.showInspector = false }
            }
        }

        // Bottom Status Strip
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 26
            color: NovaTheme.glassFill
            Text {
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
                anchors.margins: 12
                text: finder.statusMessage
                font.pixelSize: 11
                color: NovaTheme.textMuted
            }
        }
    }

    // Inline Name Input Modal (Create Folder / File / Rename)
    Rectangle {
        id: promptOverlay
        anchors.fill: parent
        visible: false
        color: "#80000000"
        z: 92

        NovaGlassSurface {
            width: 360
            height: 140
            anchors.centerIn: parent
            elevated: true
            dropShadow: true
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 12
                Text {
                    text: root.promptMode === "rename" ? "Rename Item" : (root.promptMode === "mkfile" ? "New File" : "New Folder")
                    font.pixelSize: 14; font.weight: Font.Bold; color: NovaTheme.textPrimary
                }
                NovaTextField {
                    id: promptInput
                    Layout.fillWidth: true
                    Keys.onReturnPressed: promptOkBtn.clicked()
                    Keys.onEscapePressed: promptOverlay.visible = false
                }
                RowLayout {
                    Layout.fillWidth: true
                    Item { Layout.fillWidth: true }
                    NovaButton { text: "Cancel"; onClicked: promptOverlay.visible = false }
                    NovaButton {
                        id: promptOkBtn
                        text: "Save"
                        primary: true
                        onClicked: {
                            if (root.promptMode === "mkdir") finder.createFolder(promptInput.text)
                            else if (root.promptMode === "mkfile") finder.createFile(promptInput.text)
                            else if (root.promptMode === "rename") finder.renameItem(finder.selectedPath, promptInput.text)
                            promptOverlay.visible = false
                        }
                    }
                }
            }
        }
    }

    NovaConfirmDialog {
        id: confirmDeleteDialog
        onConfirmed: {
            if (root.pendingDeletePath.length > 0) {
                finder.deletePermanently(root.pendingDeletePath)
                root.pendingDeletePath = ""
            }
        }
    }

    NovaContextMenu {
        id: fileCtxMenu
        onTriggered: function(actionId) {
            if (actionId === "open") {
                if (root.inspectedProps.isDir) finder.navigateTo(finder.selectedPath)
                else finder.openExternally(finder.selectedPath)
            } else if (actionId === "quicklook") {
                finder.previewFile(finder.selectedPath)
            } else if (actionId === "copy") {
                finder.copyToClipboard(finder.selectedPath, false)
            } else if (actionId === "cut") {
                finder.copyToClipboard(finder.selectedPath, true)
            } else if (actionId === "paste") {
                finder.pasteIntoCurrentDir()
            } else if (actionId === "rename") {
                root.promptMode = "rename"
                const parts = finder.selectedPath.split("/")
                promptInput.text = parts[parts.length - 1]
                promptOverlay.visible = true
                promptInput.forceActiveFocus()
            } else if (actionId === "props") {
                root.inspectedProps = finder.inspectProperties(finder.selectedPath)
                root.showInspector = true
            } else if (actionId === "trash") {
                finder.moveToTrash(finder.selectedPath)
            } else if (actionId === "delete") {
                root.pendingDeletePath = finder.selectedPath
                confirmDeleteDialog.ask(
                    "Delete Permanently?",
                    "This will permanently remove '" + finder.selectedPath + "' and cannot be undone.",
                    "Delete",
                    true
                )
            }
        }
    }

    function buildContextMenu(path, isDir) {
        root.inspectedProps = finder.inspectProperties(path)
        return [
            { label: isDir ? "Open Folder" : "Open with Default App", shortcut: "", actionId: "open" },
            { label: "Quick Look Preview", shortcut: "Space", actionId: "quicklook", enabled: !isDir },
            { separator: true },
            { label: "Copy", shortcut: "Ctrl+C", actionId: "copy" },
            { label: "Cut", shortcut: "Ctrl+X", actionId: "cut" },
            { label: "Paste Here", shortcut: "Ctrl+V", actionId: "paste", enabled: finder.hasClipboard },
            { label: "Rename", shortcut: "F2", actionId: "rename" },
            { label: "Get Info / Properties", shortcut: "", actionId: "props" },
            { separator: true },
            { label: "Move to Trash", shortcut: "Del", actionId: "trash" },
            { label: "Delete Permanently...", shortcut: "", actionId: "delete" }
        ]
    }
}
