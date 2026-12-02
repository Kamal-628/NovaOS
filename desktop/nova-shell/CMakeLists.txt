qt_add_library(NovaShellLib STATIC
    src/PowerStatusMonitor.cpp
    src/PowerStatusMonitor.h
    src/ShellController.cpp
    src/ShellController.h
)

target_include_directories(NovaShellLib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

target_link_libraries(NovaShellLib
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::DBus
        Qt6::Quick
        Qt6::WaylandCompositor
        Qt6::WaylandCompositorXdgShell
        NovaDesignSystem
        NovaAppKit
        NovaKWinBridge
        NovaDock
        NovaLaunchpad
)

nova_apply_compiler_options(NovaShellLib)

qt_add_executable(nova-shell
    src/main.cpp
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
        Qt6::QuickControls2
        NovaShellLib
        NovaDesignSystemplugin
        NovaAppKitplugin
        NovaDockplugin
        NovaLaunchpadplugin
)

nova_apply_compiler_options(nova-shell)

install(TARGETS nova-shell RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
nova_install_qml_module("Nova/Shell")
