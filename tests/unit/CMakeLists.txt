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
target_link_libraries(tst_app_ecosystem PRIVATE
    Qt6::Test
    NovaAppKit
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

find_package(GTest QUIET)
if(GTest_FOUND)
    add_executable(gtest_theme gtest_theme.cpp)
    target_link_libraries(gtest_theme PRIVATE GTest::gtest_main NovaDesignSystem)
    nova_apply_compiler_options(gtest_theme)
    add_test(NAME gtest_theme COMMAND gtest_theme)
else()
    message(STATUS "GTest not found; skipping optional GoogleTest target gtest_theme")
endif()
