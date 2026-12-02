qt_add_library(NovaUpdaterLib STATIC
    src/UpdaterService.cpp
    src/UpdaterService.h
    src/UpdaterClient.cpp
    src/UpdaterClient.h
)

target_include_directories(NovaUpdaterLib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

target_link_libraries(NovaUpdaterLib
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::DBus
        NovaAppKit
)

target_compile_definitions(NovaUpdaterLib
    PUBLIC
        $<$<BOOL:${NOVA_USE_BUILD_TREE_PATHS}>:NOVA_UPDATERD_EXECUTABLE="${CMAKE_SOURCE_DIR}/system/target/debug/nova-updaterd">
)

nova_apply_compiler_options(NovaUpdaterLib)

qt_add_executable(nova-updater-daemon
    src/daemon_main.cpp
)

target_link_libraries(nova-updater-daemon
    PRIVATE
        Qt6::Core
        Qt6::DBus
        NovaUpdaterLib
)

nova_apply_compiler_options(nova-updater-daemon)

qt_add_executable(nova-updater
    src/main.cpp
)

target_compile_definitions(nova-updater
    PRIVATE
        $<$<BOOL:${NOVA_USE_BUILD_TREE_PATHS}>:NOVA_UPDATER_DAEMON_EXECUTABLE="$<TARGET_FILE:nova-updater-daemon>">
)

qt_add_qml_module(nova-updater
    URI Nova.Updater
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/Updater"
    QML_FILES
        qml/Main.qml
)

target_link_libraries(nova-updater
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
        NovaUpdaterLib
)

add_dependencies(nova-updater nova-updater-daemon)
nova_apply_compiler_options(nova-updater)

install(TARGETS nova-updater nova-updater-daemon RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
nova_install_qml_module("Nova/Updater")
install(FILES nova-updater.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
