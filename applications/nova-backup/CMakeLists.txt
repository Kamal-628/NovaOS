qt_add_library(NovaBackupLib STATIC
    src/BackupService.cpp
    src/BackupService.h
    src/BackupClient.cpp
    src/BackupClient.h
)

target_include_directories(NovaBackupLib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

target_link_libraries(NovaBackupLib
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::DBus
        NovaAppKit
)

target_compile_definitions(NovaBackupLib
    PUBLIC
        $<$<BOOL:${NOVA_USE_BUILD_TREE_PATHS}>:NOVA_BACKUPD_EXECUTABLE="${CMAKE_SOURCE_DIR}/system/target/debug/nova-backupd">
)

nova_apply_compiler_options(NovaBackupLib)

qt_add_executable(nova-backup-daemon
    src/daemon_main.cpp
)

target_link_libraries(nova-backup-daemon
    PRIVATE
        Qt6::Core
        Qt6::DBus
        NovaBackupLib
)

nova_apply_compiler_options(nova-backup-daemon)

qt_add_executable(nova-backup
    src/main.cpp
)

target_compile_definitions(nova-backup
    PRIVATE
        $<$<BOOL:${NOVA_USE_BUILD_TREE_PATHS}>:NOVA_BACKUP_DAEMON_EXECUTABLE="$<TARGET_FILE:nova-backup-daemon>">
)

qt_add_qml_module(nova-backup
    URI Nova.Backup
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/Backup"
    QML_FILES
        qml/Main.qml
)

target_link_libraries(nova-backup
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
        NovaBackupLib
)

add_dependencies(nova-backup nova-backup-daemon)
nova_apply_compiler_options(nova-backup)

install(TARGETS nova-backup nova-backup-daemon RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
nova_install_qml_module("Nova/Backup")
install(FILES nova-backup.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
