import QtQuick
import QtQuick.Layouts
import QtQuick.Controls
import Nova.DesignSystem
import Nova.AppKit

NovaAppWindow {
    id: root
    width: 920
    height: 600
    minimumWidth: 600
    minimumHeight: 380
    title: "Nova Terminal"
    frameTitle: "Nova Terminal"
    frameSubtitle: terminal.currentTitle

    property bool searchVisible: false

    function copySelection() {
        terminal.copyToClipboard(termArea.selectedText)
    }

    function pasteClipboard(allowSelectionFallback) {
        terminal.pasteFromClipboard(Boolean(allowSelectionFallback))
        termArea.forceActiveFocus()
    }

    onClosing: terminal.closeAllTabs()

    Shortcut {
        sequence: "Ctrl+Shift+T"
        onActivated: {
            terminal.createTab()
            termArea.forceActiveFocus()
        }
    }
    Shortcut {
        sequence: "Ctrl+Shift+W"
        onActivated: {
            if (tabListView.count > 1) {
                terminal.closeTab(terminal.currentTabIndex)
                termArea.forceActiveFocus()
            }
        }
    }
    Shortcut {
        sequence: "Ctrl+Tab"
        onActivated: {
            terminal.nextTab()
            termArea.forceActiveFocus()
        }
    }
    Shortcut {
        sequence: "Ctrl+Shift+F"
        onActivated: {
            root.searchVisible = !root.searchVisible
            if (root.searchVisible) {
                searchInput.forceActiveFocus()
            } else {
                termArea.forceActiveFocus()
            }
        }
    }
    Shortcut { sequence: "Ctrl+Shift+C"; onActivated: root.copySelection() }
    Shortcut {
        sequence: "Ctrl+Shift+V"
        onActivated: root.pasteClipboard(false)
    }
    Shortcut {
        sequence: "Shift+Insert"
        onActivated: root.pasteClipboard(true)
    }
    Shortcut {
        sequence: "Ctrl+="
        onActivated: {
            terminal.fontSize = terminal.fontSize + 1
            novaPreferences.setValue("terminal/fontSize", terminal.fontSize)
        }
    }
    Shortcut {
        sequence: "Ctrl+-"
        onActivated: {
            terminal.fontSize = terminal.fontSize - 1
            novaPreferences.setValue("terminal/fontSize", terminal.fontSize)
        }
    }

    Connections {
        target: terminal
        function onCurrentTabChanged() {
            ptySurface.syncPtySize()
            if (!root.searchVisible) {
                termArea.forceActiveFocus()
            }
        }
        function onPreferencesChanged() {
            ptySurface.syncPtySize()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Single Tab Strip Immediately Below Title Bar
        NovaToolbar {
            NovaButton {
                text: "+ Tab"
                onClicked: {
                    terminal.createTab()
                    termArea.forceActiveFocus()
                }
            }

            ListView {
                id: tabListView
                Layout.fillWidth: true
                Layout.preferredHeight: 32
                orientation: ListView.Horizontal
                spacing: 6
                clip: true
                model: terminal

                delegate: Rectangle {
                    required property int index
                    required property string title
                    required property bool running

                    readonly property bool isCurrent: terminal.currentTabIndex === index
                    width: Math.max(112, tabRow.implicitWidth + 20)
                    height: 30
                    radius: 7
                    color: isCurrent ? NovaTheme.accentColor : NovaTheme.glassFill
                    border.width: 1
                    border.color: isCurrent ? NovaTheme.accentColor : NovaTheme.glassBorder

                    Row {
                        id: tabRow
                        anchors.centerIn: parent
                        spacing: 8

                        Text {
                            text: (running ? "● " : "○ ") + title
                            font.family: NovaTheme.fontFamilySans
                            font.pixelSize: 12
                            font.weight: isCurrent ? Font.DemiBold : Font.Normal
                            color: isCurrent ? "#FFFFFF" : NovaTheme.textPrimary
                        }

                        Text {
                            visible: tabListView.count > 1
                            text: "×"
                            font.pixelSize: 13
                            color: isCurrent ? "#E2E8F0" : NovaTheme.textMuted
                            MouseArea {
                                anchors.fill: parent
                                anchors.margins: -3
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    terminal.closeTab(index)
                                    termArea.forceActiveFocus()
                                }
                            }
                        }
                    }

                    MouseArea {
                        anchors.fill: parent
                        z: -1
                        cursorShape: Qt.PointingHandCursor
                        onClicked: {
                            terminal.currentTabIndex = index
                            termArea.forceActiveFocus()
                        }
                    }
                }
            }

            NovaButton {
                text: "A−"
                implicitWidth: 34
                onClicked: {
                    terminal.fontSize = terminal.fontSize - 1
                    novaPreferences.setValue("terminal/fontSize", terminal.fontSize)
                    termArea.forceActiveFocus()
                }
            }

            NovaButton {
                text: "A+"
                implicitWidth: 34
                onClicked: {
                    terminal.fontSize = terminal.fontSize + 1
                    novaPreferences.setValue("terminal/fontSize", terminal.fontSize)
                    termArea.forceActiveFocus()
                }
            }

            NovaButton {
                objectName: "copyToolbarButton"
                text: "Copy"
                enabled: termArea.selectedText.length > 0
                enabledState: termArea.selectedText.length > 0
                onClicked: {
                    root.copySelection()
                    termArea.forceActiveFocus()
                }
            }

            NovaButton {
                objectName: "pasteToolbarButton"
                text: "Paste"
                onClicked: root.pasteClipboard(false)
            }

            NovaButton {
                text: "Search"
                primary: root.searchVisible
                onClicked: {
                    root.searchVisible = !root.searchVisible
                    if (root.searchVisible) {
                        searchInput.forceActiveFocus()
                    } else {
                        termArea.forceActiveFocus()
                    }
                }
            }

            NovaButton {
                text: terminal.darkTerminalTheme ? "Dark" : "Light"
                onClicked: {
                    terminal.darkTerminalTheme = !terminal.darkTerminalTheme
                    novaPreferences.setValue("terminal/dark", terminal.darkTerminalTheme)
                    termArea.forceActiveFocus()
                }
            }
        }

        // Optional Search Strip
        NovaGlassSurface {
            visible: root.searchVisible
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            cornerRadius: 0

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 12
                anchors.rightMargin: 12
                spacing: 8

                NovaTextField {
                    id: searchInput
                    Layout.preferredWidth: 240
                    placeholderText: "Search terminal output..."
                    onTextChanged: terminal.searchQuery = text
                    Keys.onReturnPressed: terminal.nextSearchMatch()
                    Keys.onEscapePressed: {
                        root.searchVisible = false
                        termArea.forceActiveFocus()
                    }
                }

                Text {
                    Layout.fillWidth: true
                    text: terminal.searchMatchCount > 0
                          ? terminal.searchPreviewLine
                          : (terminal.searchQuery.length > 0 ? "No matches" : "")
                    font.family: NovaTheme.fontFamilyMono
                    font.pixelSize: 11
                    color: NovaTheme.textSecondary
                    elide: Text.ElideRight
                }

                NovaButton { text: "Prev"; implicitHeight: 26; onClicked: terminal.previousSearchMatch() }
                NovaButton { text: "Next"; implicitHeight: 26; onClicked: terminal.nextSearchMatch() }
                NovaButton {
                    text: "Close"
                    implicitHeight: 26
                    onClicked: {
                        root.searchVisible = false
                        termArea.forceActiveFocus()
                    }
                }
            }
        }

        // Embedded Real PTY Surface
        Rectangle {
            id: ptySurface
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: terminal.darkTerminalTheme ? "#090D16" : "#F8FAFC"

            onWidthChanged: syncPtySize()
            onHeightChanged: syncPtySize()
            Component.onCompleted: syncPtySize()

            function syncPtySize() {
                const charW = Math.max(7, terminal.fontSize * 0.62)
                const lineH = Math.max(14, terminal.fontSize * 1.35)
                const cols = Math.max(20, Math.floor((width - 24) / charW))
                const rows = Math.max(5, Math.floor((height - 20) / lineH))
                terminal.resizeCurrentPty(cols, rows)
            }

            Flickable {
                id: scrollArea
                anchors.fill: parent
                anchors.margins: 10
                contentWidth: width
                contentHeight: Math.max(height, termArea.implicitHeight)
                clip: true

                onContentHeightChanged: {
                    if (contentHeight > height) {
                        contentY = contentHeight - height
                    } else {
                        contentY = 0
                    }
                }

                TextEdit {
                    id: termArea
                    objectName: "termArea"
                    width: scrollArea.width
                    height: Math.max(scrollArea.height, implicitHeight)
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    text: terminal.currentOutput
                    font.family: NovaTheme.fontFamilyMono
                    font.pixelSize: terminal.fontSize
                    color: terminal.darkTerminalTheme ? "#E2E8F0" : "#0F172A"
                    selectionColor: NovaTheme.accentColor
                    focus: true

                    Keys.onShortcutOverride: function(event) {
                        const ctrlShift = (event.modifiers & Qt.ControlModifier) && (event.modifiers & Qt.ShiftModifier)
                        const isTerminalShortcut =
                            (ctrlShift && (event.key === Qt.Key_V || event.key === Qt.Key_C ||
                                           event.key === Qt.Key_F || event.key === Qt.Key_T ||
                                           event.key === Qt.Key_W)) ||
                            (event.key === Qt.Key_Insert && (event.modifiers & Qt.ShiftModifier))
                        if (isTerminalShortcut) {
                            event.accepted = false
                        }
                    }

                    Keys.onPressed: function(event) {
                        if (event.modifiers & Qt.ControlModifier && event.modifiers & Qt.ShiftModifier) {
                            if (event.key === Qt.Key_V) {
                                root.pasteClipboard(false)
                                event.accepted = true
                                return
                            }
                            if (event.key === Qt.Key_C) {
                                root.copySelection()
                                event.accepted = true
                                return
                            }
                            event.accepted = false
                            return
                        }
                        if (event.key === Qt.Key_Insert && (event.modifiers & Qt.ShiftModifier)) {
                            root.pasteClipboard(true)
                            event.accepted = true
                            return
                        }
                        terminal.handleKeyInput(event.key, event.modifiers, event.text)
                        event.accepted = true
                    }
                }
            }

            MouseArea {
                id: termRightClickArea
                objectName: "termRightClickArea"
                anchors.fill: parent
                acceptedButtons: Qt.RightButton
                onPressed: function(mouse) {
                    mouse.accepted = true
                    const pos = mapToItem(contextOverlay, mouse.x, mouse.y)
                    termContextMenu.showAt(pos.x, pos.y, [
                        {
                            actionId: "copy",
                            label: "Copy",
                            shortcut: "Ctrl+Shift+C",
                            enabled: termArea.selectedText.length > 0
                        },
                        {
                            actionId: "paste",
                            label: "Paste",
                            shortcut: "Ctrl+Shift+V",
                            enabled: true
                        }
                    ])
                }
            }
        }
    }

    Item {
        id: contextOverlay
        anchors.fill: parent
        z: 90

        NovaContextMenu {
            id: termContextMenu
            objectName: "termContextMenu"
            onTriggered: function(actionId) {
                if (actionId === "copy") {
                    root.copySelection()
                    termArea.forceActiveFocus()
                } else if (actionId === "paste") {
                    root.pasteClipboard(false)
                }
            }
            onClosed: termArea.forceActiveFocus()
        }
    }
}
