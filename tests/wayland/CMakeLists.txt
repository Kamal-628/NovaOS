find_package(Qt6 6.5 REQUIRED COMPONENTS Test Gui Quick WaylandCompositor WaylandCompositorXdgShell)

qt_add_executable(tst_wayland_session tst_wayland_session.cpp)
target_link_libraries(tst_wayland_session
    PRIVATE
        Qt6::Test
        Qt6::Gui
        Qt6::Quick
        NovaKWinBridge
)
target_compile_definitions(tst_wayland_session
    PRIVATE
        NOVA_SETTINGS_EXECUTABLE="$<TARGET_FILE:nova-settings>"
        NOVA_TERMINAL_EXECUTABLE="$<TARGET_FILE:nova-terminal>"
)
nova_apply_compiler_options(tst_wayland_session)

add_test(NAME tst_wayland_session COMMAND tst_wayland_session)
set_tests_properties(tst_wayland_session PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
