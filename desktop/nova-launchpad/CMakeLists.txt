qt_add_library(NovaLaunchpad STATIC)

qt_add_qml_module(NovaLaunchpad
    URI Nova.Launchpad
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/Launchpad"
    SOURCES
        include/nova/launchpad/LauncherModel.h
        src/LauncherModel.cpp
    QML_FILES
        qml/LaunchpadOverlay.qml
)

target_include_directories(NovaLaunchpad
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include/nova/launchpad
)

target_link_libraries(NovaLaunchpad
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        NovaDesignSystem
        NovaKWinBridge
)

nova_apply_compiler_options(NovaLaunchpad)

nova_install_qml_module("Nova/Launchpad")

if(NOVA_INSTALL_DEVEL)
    install(TARGETS NovaLaunchpad ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
    install(
        FILES include/nova/launchpad/LauncherModel.h
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/nova/launchpad"
    )
endif()
