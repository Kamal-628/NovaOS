find_package(Qt6 6.5 REQUIRED COMPONENTS Test)

qt_add_executable(tst_design_system tst_design_system.cpp)
target_link_libraries(tst_design_system PRIVATE Qt6::Test NovaDesignSystem)
nova_apply_compiler_options(tst_design_system)
add_test(NAME tst_design_system COMMAND tst_design_system)
set_tests_properties(tst_design_system PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_shell_models tst_shell_models.cpp)
target_link_libraries(tst_shell_models PRIVATE Qt6::Test NovaDock NovaLaunchpad)
nova_apply_compiler_options(tst_shell_models)
add_test(NAME tst_shell_models COMMAND tst_shell_models)
set_tests_properties(tst_shell_models PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_system_info tst_system_info.cpp)
target_link_libraries(tst_system_info PRIVATE Qt6::Test NovaSettingsLib)
nova_apply_compiler_options(tst_system_info)
add_test(NAME tst_system_info COMMAND tst_system_info)
set_tests_properties(tst_system_info PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_kwin_bridge tst_kwin_bridge.cpp)
target_link_libraries(tst_kwin_bridge PRIVATE Qt6::Test NovaKWinBridge)
nova_apply_compiler_options(tst_kwin_bridge)
add_test(NAME tst_kwin_bridge COMMAND tst_kwin_bridge)
set_tests_properties(tst_kwin_bridge PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_app_ecosystem tst_app_ecosystem.cpp)
target_compile_definitions(tst_app_ecosystem PRIVATE
    NOVA_QML_IMPORT_DIR="${CMAKE_BINARY_DIR}/qml"
    NOVA_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(tst_app_ecosystem PRIVATE
    Qt6::Test
    Qt6::Quick
    Qt6::QuickControls2
    NovaDesignSystem
    NovaDesignSystemplugin
    NovaAppKit
    NovaAppKitplugin
    NovaSettingsLib
    NovaFinderLib
    NovaTerminalLib
    NovaPreviewLib
)
nova_apply_compiler_options(tst_app_ecosystem)
add_test(NAME tst_app_ecosystem COMMAND tst_app_ecosystem)
set_tests_properties(tst_app_ecosystem PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_wifi_bluetooth tst_wifi_bluetooth.cpp)
target_link_libraries(tst_wifi_bluetooth PRIVATE
    Qt6::Test
    Qt6::DBus
    NovaSettingsLib
)
nova_apply_compiler_options(tst_wifi_bluetooth)
add_test(NAME tst_wifi_bluetooth COMMAND tst_wifi_bluetooth)
set_tests_properties(tst_wifi_bluetooth PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_performance_center tst_performance_center.cpp)
target_link_libraries(tst_performance_center PRIVATE
    Qt6::Test
    Qt6::DBus
    NovaPerformanceLib
)
nova_apply_compiler_options(tst_performance_center)
add_test(NAME tst_performance_center COMMAND tst_performance_center)
set_tests_properties(tst_performance_center PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_security_center tst_security_center.cpp)
target_link_libraries(tst_security_center PRIVATE
    Qt6::Test
    Qt6::DBus
    NovaSecurityLib
)
nova_apply_compiler_options(tst_security_center)
add_test(NAME tst_security_center COMMAND tst_security_center)
set_tests_properties(tst_security_center PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_updater tst_updater.cpp)
target_link_libraries(tst_updater PRIVATE
    Qt6::Test
    Qt6::DBus
    NovaUpdaterLib
)
nova_apply_compiler_options(tst_updater)
add_test(NAME tst_updater COMMAND tst_updater)
set_tests_properties(tst_updater PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_backup tst_backup.cpp)
target_link_libraries(tst_backup PRIVATE
    Qt6::Test
    Qt6::DBus
    NovaBackupLib
)
nova_apply_compiler_options(tst_backup)
add_test(NAME tst_backup COMMAND tst_backup)
set_tests_properties(tst_backup PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_installer tst_installer.cpp)
target_compile_definitions(tst_installer PRIVATE NOVA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(tst_installer PRIVATE
    Qt6::Test
)
nova_apply_compiler_options(tst_installer)
add_test(NAME tst_installer COMMAND tst_installer)
set_tests_properties(tst_installer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_appearance tst_appearance.cpp)
target_compile_definitions(tst_appearance PRIVATE
    NOVA_QML_IMPORT_DIR="${CMAKE_BINARY_DIR}/qml"
    NOVA_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(tst_appearance PRIVATE
    Qt6::Test
    Qt6::DBus
    Qt6::Quick
    Qt6::QuickControls2
    NovaDesignSystem
    NovaDesignSystemplugin
    NovaAppKit
    NovaAppKitplugin
    NovaSettingsLib
    NovaShellLib
)
nova_apply_compiler_options(tst_appearance)
add_test(NAME tst_appearance COMMAND tst_appearance)
set_tests_properties(tst_appearance PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_shell_ux tst_shell_ux.cpp)
target_link_libraries(tst_shell_ux PRIVATE
    Qt6::Test
    Qt6::DBus
    NovaDesignSystem
    NovaAppKit
    NovaSettingsLib
    NovaShellLib
)
nova_apply_compiler_options(tst_shell_ux)
add_test(NAME tst_shell_ux COMMAND tst_shell_ux)
set_tests_properties(tst_shell_ux PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_display_management tst_display_management.cpp)
target_link_libraries(tst_display_management PRIVATE
    Qt6::Test
    Qt6::DBus
    NovaDesignSystem
    NovaAppKit
    NovaKWinBridge
    NovaSettingsLib
    NovaShellLib
)
nova_apply_compiler_options(tst_display_management)
add_test(NAME tst_display_management COMMAND tst_display_management)
set_tests_properties(tst_display_management PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_wallpaper tst_wallpaper.cpp)
target_link_libraries(tst_wallpaper PRIVATE
    Qt6::Test
    Qt6::DBus
    NovaDesignSystem
    NovaAppKit
    NovaShellLib
)
nova_apply_compiler_options(tst_wallpaper)
add_test(NAME tst_wallpaper COMMAND tst_wallpaper)
set_tests_properties(tst_wallpaper PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_staging tst_staging.cpp)
target_compile_definitions(tst_staging PRIVATE
    NOVA_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    NOVA_BINARY_DIR="${CMAKE_BINARY_DIR}"
    NOVA_INSTALL_QMLDIR_REL="${NOVA_INSTALL_QMLDIR}"
    NOVA_INSTALL_PREFIX_VAL="${CMAKE_INSTALL_PREFIX}"
)
target_link_libraries(tst_staging PRIVATE
    Qt6::Test
    NovaAppKit
)
nova_apply_compiler_options(tst_staging)
add_test(NAME tst_staging COMMAND tst_staging)
set_tests_properties(tst_staging PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(tst_polkit_hardening tst_polkit_hardening.cpp)
target_link_libraries(tst_polkit_hardening PRIVATE
    Qt6::Test
    Qt6::DBus
    NovaAppKit
)
nova_apply_compiler_options(tst_polkit_hardening)
add_test(NAME tst_polkit_hardening COMMAND tst_polkit_hardening)
set_tests_properties(tst_polkit_hardening PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

find_package(GTest QUIET)
if(GTest_FOUND)
    add_executable(gtest_theme gtest_theme.cpp)
    target_link_libraries(gtest_theme PRIVATE GTest::gtest_main NovaDesignSystem)
    nova_apply_compiler_options(gtest_theme)
    add_test(NAME gtest_theme COMMAND gtest_theme)
else()
    message(STATUS "GTest not found; skipping optional GoogleTest target gtest_theme")
endif()
