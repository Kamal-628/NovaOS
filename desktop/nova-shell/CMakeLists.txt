qt_add_executable(nova-shell
    src/main.cpp
    src/ShellController.cpp
    src/ShellController.h
)

qt_add_qml_module(nova-shell
    URI Nova.Shell
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/Shell"
    QML_FILES
        qml/Main.qml
        qml/MissionControlView.qml
        qml/AppSwitcherOverlay.qml
)

target_link_libraries(nova-shell
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::DBus
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::WaylandCompositor
        Qt6::WaylandCompositorXdgShell
        NovaDesignSystem
        NovaDesignSystemplugin
        NovaKWinBridge
        NovaDock
        NovaDockplugin
        NovaLaunchpad
        NovaLaunchpadplugin
)

nova_apply_compiler_options(nova-shell)
