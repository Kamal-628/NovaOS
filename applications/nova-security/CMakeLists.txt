qt_add_library(NovaSecurityLib STATIC
    src/SecurityService.cpp
    src/SecurityService.h
    src/SecurityClient.cpp
    src/SecurityClient.h
)

target_include_directories(NovaSecurityLib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

target_link_libraries(NovaSecurityLib
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::DBus
        NovaAppKit
)

target_compile_definitions(NovaSecurityLib
    PUBLIC
        $<$<BOOL:${NOVA_USE_BUILD_TREE_PATHS}>:NOVA_SECURITYD_EXECUTABLE="${CMAKE_SOURCE_DIR}/system/target/debug/nova-securityd">
)

nova_apply_compiler_options(NovaSecurityLib)

qt_add_executable(nova-security-daemon
    src/daemon_main.cpp
)

target_link_libraries(nova-security-daemon
    PRIVATE
        Qt6::Core
        Qt6::DBus
        NovaSecurityLib
)

nova_apply_compiler_options(nova-security-daemon)

qt_add_executable(nova-security
    src/main.cpp
)

target_compile_definitions(nova-security
    PRIVATE
        $<$<BOOL:${NOVA_USE_BUILD_TREE_PATHS}>:NOVA_SECURITY_DAEMON_EXECUTABLE="$<TARGET_FILE:nova-security-daemon>">
)

qt_add_qml_module(nova-security
    URI Nova.Security
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/Security"
    QML_FILES
        qml/Main.qml
)

target_link_libraries(nova-security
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
        NovaSecurityLib
)

add_dependencies(nova-security nova-security-daemon)
nova_apply_compiler_options(nova-security)

install(TARGETS nova-security nova-security-daemon RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
nova_install_qml_module("Nova/Security")
install(FILES nova-security.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
