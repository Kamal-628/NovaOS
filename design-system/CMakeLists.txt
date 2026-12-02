find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Quick QuickControls2 QuickEffects Svg)

qt_add_library(NovaDesignSystem STATIC)

qt_add_qml_module(NovaDesignSystem
    URI Nova.DesignSystem
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/DesignSystem"
    SOURCES
        include/nova/designsystem/NovaTheme.h
        src/NovaTheme.cpp
    QML_FILES
        qml/NovaGlassSurface.qml
        qml/NovaButton.qml
        qml/NovaWindowFrame.qml
        qml/NovaMenuBarItem.qml
        qml/NovaTextField.qml
        qml/NovaCard.qml
        qml/NovaContextMenu.qml
        qml/NovaSwitch.qml
        qml/NovaSlider.qml
        qml/NovaSegmentedControl.qml
)

qt_add_resources(NovaDesignSystem "nova_branding_assets"
    PREFIX "/nova/branding"
    BASE "${CMAKE_SOURCE_DIR}/branding"
    FILES
        ${CMAKE_SOURCE_DIR}/branding/icons/nova-logo.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-settings.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-files.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-launchpad.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-terminal.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-browser.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-notes.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-preview.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-performance.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-security.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-updater.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-backup.svg
        ${CMAKE_SOURCE_DIR}/branding/wallpapers/nova-aurora-dark.svg
        ${CMAKE_SOURCE_DIR}/branding/wallpapers/nova-aurora-light.svg
)

target_include_directories(NovaDesignSystem
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include/nova/designsystem
)

target_link_libraries(NovaDesignSystem
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::QuickEffects
        Qt6::Svg
)

nova_apply_compiler_options(NovaDesignSystem)

nova_install_qml_module("Nova/DesignSystem")

install(
    FILES
        ${CMAKE_SOURCE_DIR}/branding/icons/nova-logo.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-settings.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-files.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-launchpad.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-terminal.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-browser.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-notes.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-preview.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-performance.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-security.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-updater.svg
        ${CMAKE_SOURCE_DIR}/branding/icons/app-backup.svg
    DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
)

install(
    FILES
        ${CMAKE_SOURCE_DIR}/branding/wallpapers/nova-aurora-dark.svg
        ${CMAKE_SOURCE_DIR}/branding/wallpapers/nova-aurora-light.svg
    DESTINATION "${CMAKE_INSTALL_DATADIR}/novaos/wallpapers"
)

install(
    FILES
        ${CMAKE_SOURCE_DIR}/branding/brand-tokens.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/novaos"
)

if(NOVA_INSTALL_DEVEL)
    install(TARGETS NovaDesignSystem ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
    install(
        FILES include/nova/designsystem/NovaTheme.h
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/nova/designsystem"
    )
endif()

add_subdirectory(appkit)
