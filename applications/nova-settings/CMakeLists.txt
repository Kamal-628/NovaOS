qt_add_library(NovaSettingsLib STATIC
    src/SettingsNavigator.cpp
    src/SettingsNavigator.h
    src/SystemInfoProvider.cpp
    src/SystemInfoProvider.h
    src/SystemBackend.cpp
    src/SystemBackend.h
    src/PolkitHelper.h
    src/NetworkManagerBackend.cpp
    src/NetworkManagerBackend.h
    src/BluetoothBackend.cpp
    src/BluetoothBackend.h
)

target_include_directories(NovaSettingsLib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

target_link_libraries(NovaSettingsLib
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::DBus
        NovaKWinBridge
        NovaAppKit
)

nova_apply_compiler_options(NovaSettingsLib)

qt_add_executable(nova-settings
    src/main.cpp
)

qt_add_qml_module(nova-settings
    URI Nova.Settings
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/Settings"
    QML_FILES
        qml/Main.qml
        qml/WallpaperSettingsPage.qml
        qml/WifiSettingsPage.qml
        qml/BluetoothSettingsPage.qml
)

target_link_libraries(nova-settings
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::DBus
        Qt6::Quick
        Qt6::QuickControls2
        NovaDesignSystem
        NovaDesignSystemplugin
        NovaAppKit
        NovaAppKitplugin
        NovaKWinBridge
        NovaSettingsLib
)

nova_apply_compiler_options(nova-settings)

install(TARGETS nova-settings RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
nova_install_qml_module("Nova/Settings")
install(FILES nova-settings.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
