import QtQuick
import QtTest
import Nova.DesignSystem

TestCase {
    name: "NovaDesignSystemQml"
    width: 480
    height: 360
    visible: true
    when: windowShown

    NovaGlassSurface {
        id: surface
        width: 200
        height: 100
        elevated: true
        dropShadow: true
    }

    NovaButton {
        id: button
        text: "Apply"
        primary: true
        y: 120
    }

    NovaWindowFrame {
        id: winFrame
        x: 220
        y: 10
        width: 240
        height: 180
        title: "Test Window"
        showTileActions: true
    }

    NovaContextMenu {
        id: ctxMenu
    }

    NovaSwitch {
        id: toggleSwitch
        y: 170
    }

    NovaSegmentedControl {
        id: segmented
        y: 210
        model: ["Dark", "Light"]
    }

    NovaSlider {
        id: opacitySlider
        y: 255
        from: 0.35
        to: 0.96
        value: 0.76
    }

    function test_theme_toggle_updates_surface() {
        NovaTheme.darkMode = true
        wait(220)
        const darkColor = surface.color.toString()
        NovaTheme.toggleTheme()
        verify(!NovaTheme.darkMode)
        tryVerify(function() {
            return surface.color.toString() !== darkColor
        }, 500)
        NovaTheme.darkMode = true
    }

    function test_button_click_signal() {
        let count = 0
        button.clicked.connect(function() { count += 1 })
        mouseClick(button)
        compare(count, 1)
    }

    function test_context_menu_keyboard_and_trigger() {
        let triggeredId = ""
        ctxMenu.triggered.connect(function(id) { triggeredId = id })
        ctxMenu.showAt(40, 40, [
            { label: "First", shortcut: "", actionId: "act-1" },
            { separator: true },
            { label: "Second", shortcut: "", actionId: "act-2" }
        ])
        verify(ctxMenu.open)
        keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Down)
        keyClick(Qt.Key_Return)
        compare(triggeredId, "act-2")
        verify(!ctxMenu.open)
    }

    function test_switch_segmented_and_slider() {
        let switched = false
        toggleSwitch.toggled.connect(function(v) { switched = v })
        mouseClick(toggleSwitch)
        verify(toggleSwitch.checked)
        verify(switched)

        let segIdx = -1
        segmented.activated.connect(function(i) { segIdx = i })
        mouseClick(segmented, segmented.width * 0.75, segmented.height / 2)
        compare(segIdx, 1)
        compare(segmented.currentIndex, 1)

        mouseClick(opacitySlider, opacitySlider.width * 0.9, opacitySlider.height / 2)
        verify(opacitySlider.value > 0.8)
    }
}
