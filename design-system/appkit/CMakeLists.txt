qt_add_library(NovaAppKit STATIC)

qt_add_qml_module(NovaAppKit
    URI Nova.AppKit
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/AppKit"
    SOURCES
        include/nova/appkit/NovaApplication.h
        include/nova/appkit/NovaNotificationClient.h
        include/nova/appkit/NovaPolkitHelper.h
        include/nova/appkit/NovaPreferences.h
        include/nova/appkit/NovaRuntimePaths.h
        include/nova/appkit/NovaThemeController.h
        include/nova/appkit/NovaWallpaperController.h
        src/NovaApplication.cpp
        src/NovaNotificationClient.cpp
        src/NovaPolkitHelper.cpp
        src/NovaPreferences.cpp
        src/NovaRuntimePaths.cpp
        src/NovaThemeController.cpp
        src/NovaWallpaperController.cpp
    QML_FILES
        qml/NovaAppWindow.qml
        qml/NovaToolbar.qml
        qml/NovaFileDialog.qml
        qml/NovaConfirmDialog.qml
)

target_include_directories(NovaAppKit
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include/nova/appkit
)

target_compile_definitions(NovaAppKit
    PRIVATE
        NOVA_INSTALL_BINDIR="${CMAKE_INSTALL_FULL_BINDIR}"
        NOVA_INSTALL_DATADIR="${CMAKE_INSTALL_FULL_DATADIR}"
        $<$<BOOL:${NOVA_USE_BUILD_TREE_PATHS}>:NOVA_BRANDING_WALLPAPERS_DIR="${CMAKE_SOURCE_DIR}/branding/wallpapers">
)

target_link_libraries(NovaAppKit
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::DBus
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::QuickDialogs2
        NovaDesignSystem
)

nova_apply_compiler_options(NovaAppKit)

nova_install_qml_module("Nova/AppKit")

if(NOVA_INSTALL_DEVEL)
    install(TARGETS NovaAppKit ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
    install(
        FILES
            include/nova/appkit/NovaApplication.h
            include/nova/appkit/NovaNotificationClient.h
            include/nova/appkit/NovaPolkitHelper.h
            include/nova/appkit/NovaPreferences.h
            include/nova/appkit/NovaRuntimePaths.h
            include/nova/appkit/NovaThemeController.h
            include/nova/appkit/NovaWallpaperController.h
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/nova/appkit"
    )
endif()
