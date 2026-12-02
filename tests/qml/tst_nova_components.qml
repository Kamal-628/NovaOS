import QtQuick
import QtTest
import Nova.DesignSystem

TestCase {
    name: "NovaDesignSystemQml"
    width: 400
    height: 300
    visible: true
    when: windowShown

    NovaGlassSurface {
        id: surface
        width: 200
        height: 100
        elevated: true
    }

    NovaButton {
        id: button
        text: "Apply"
        primary: true
        y: 120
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
}
