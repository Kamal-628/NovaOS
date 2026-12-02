import QtQuick
import QtTest
import Nova.DesignSystem
import Nova.AppKit

TestCase {
    name: "NovaAppKitQml"
    width: 520
    height: 360
    visible: true
    when: windowShown

    Column {
        anchors.fill: parent

        NovaToolbar {
            id: toolbar
            width: parent.width

            NovaButton {
                id: toolBtn
                text: "Action"
            }
        }
    }

    NovaConfirmDialog {
        id: confirmDialog
    }

    NovaAppWindow {
        id: appWindowSample
        visible: false
        title: "Sample Window"
        frameTitle: "Sample Window"
    }

    function test_toolbar_and_confirm_dialog() {
        verify(appWindowSample.showClientFrame)
        verify(toolbar.height > 0)
        verify(toolBtn.visible)

        let confirmedCount = 0
        let cancelledCount = 0
        confirmDialog.confirmed.connect(function() { confirmedCount += 1 })
        confirmDialog.cancelled.connect(function() { cancelledCount += 1 })

        confirmDialog.ask("Delete File?", "This cannot be undone.", "Delete", true)
        verify(confirmDialog.open)
        compare(confirmDialog.heading, "Delete File?")

        keyClick(Qt.Key_Escape)
        verify(!confirmDialog.open)
        compare(cancelledCount, 1)
        compare(confirmedCount, 0)
    }
}
