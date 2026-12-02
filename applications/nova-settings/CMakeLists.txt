qt_add_library(NovaSettingsLib STATIC
    src/SystemInfoProvider.cpp
    src/SystemInfoProvider.h
)

target_include_directories(NovaSettingsLib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

target_link_libraries(NovaSettingsLib
    PUBLIC
        Qt6::Core
)

nova_apply_compiler_options(NovaSettingsLib)

qt_add_executable(nova-settings
    src/main.cpp
)

qt_add_qml_module(nova-settings
    URI Nova.Settings
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    QML_FILES
        qml/Main.qml
)

target_link_libraries(nova-settings
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::QuickControls2
        NovaDesignSystem
        NovaDesignSystemplugin
        NovaSettingsLib
)

nova_apply_compiler_options(nova-settings)
