qt_add_library(NovaPerformanceLib STATIC
    src/PerformanceService.cpp
    src/PerformanceService.h
    src/PerformanceClient.cpp
    src/PerformanceClient.h
)

target_include_directories(NovaPerformanceLib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

target_link_libraries(NovaPerformanceLib
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::DBus
        NovaAppKit
)

target_compile_definitions(NovaPerformanceLib
    PUBLIC
        $<$<BOOL:${NOVA_USE_BUILD_TREE_PATHS}>:NOVA_PERFD_EXECUTABLE="${CMAKE_SOURCE_DIR}/system/target/debug/nova-perfd">
)

nova_apply_compiler_options(NovaPerformanceLib)

qt_add_executable(nova-performance-daemon
    src/daemon_main.cpp
)

target_link_libraries(nova-performance-daemon
    PRIVATE
        Qt6::Core
        Qt6::DBus
        NovaPerformanceLib
)

nova_apply_compiler_options(nova-performance-daemon)

qt_add_executable(nova-performance
    src/main.cpp
)

target_compile_definitions(nova-performance
    PRIVATE
        $<$<BOOL:${NOVA_USE_BUILD_TREE_PATHS}>:NOVA_PERF_DAEMON_EXECUTABLE="$<TARGET_FILE:nova-performance-daemon>">
)

qt_add_qml_module(nova-performance
    URI Nova.Performance
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/Performance"
    QML_FILES
        qml/Main.qml
        qml/MetricHistoryGraph.qml
)

target_link_libraries(nova-performance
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
        NovaPerformanceLib
)

add_dependencies(nova-performance nova-performance-daemon)
nova_apply_compiler_options(nova-performance)

install(TARGETS nova-performance nova-performance-daemon RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
nova_install_qml_module("Nova/Performance")
install(FILES nova-performance.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
