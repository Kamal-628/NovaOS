find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui DBus Quick WaylandCompositor WaylandCompositorXdgShell)
find_program(WAYLAND_SCANNER_EXECUTABLE wayland-scanner REQUIRED)
find_library(WAYLAND_SERVER_LIBRARY NAMES wayland-server REQUIRED)

set(APPMENU_PROTOCOL_XML "/usr/share/qt6/wayland/protocols/appmenu/appmenu.xml")
if(NOT EXISTS "${APPMENU_PROTOCOL_XML}")
    message(FATAL_ERROR "Expected appmenu.xml at ${APPMENU_PROTOCOL_XML}")
endif()

set(APPMENU_HEADER "${CMAKE_CURRENT_BINARY_DIR}/wayland-appmenu-server-protocol.h")
set(APPMENU_CODE "${CMAKE_CURRENT_BINARY_DIR}/wayland-appmenu-protocol.c")

add_custom_command(
    OUTPUT "${APPMENU_HEADER}"
    COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" server-header "${APPMENU_PROTOCOL_XML}" "${APPMENU_HEADER}"
    DEPENDS "${APPMENU_PROTOCOL_XML}"
    COMMENT "Generating Wayland server header for org_kde_kwin_appmenu"
)

add_custom_command(
    OUTPUT "${APPMENU_CODE}"
    COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" private-code "${APPMENU_PROTOCOL_XML}" "${APPMENU_CODE}"
    DEPENDS "${APPMENU_PROTOCOL_XML}"
    COMMENT "Generating Wayland protocol code for org_kde_kwin_appmenu"
)

qt_add_library(NovaKWinBridge STATIC
    include/nova/compositor/AppMenuProtocol.h
    include/nova/compositor/DesktopAppScanner.h
    include/nova/compositor/DisplayModel.h
    include/nova/compositor/KWinDBusClient.h
    include/nova/compositor/NovaWaylandServer.h
    include/nova/compositor/WaylandWindowModel.h
    src/AppMenuProtocol.cpp
    src/DesktopAppScanner.cpp
    src/DisplayModel.cpp
    src/KWinDBusClient.cpp
    src/NovaWaylandServer.cpp
    src/WaylandWindowModel.cpp
    "${APPMENU_HEADER}"
    "${APPMENU_CODE}"
)

target_include_directories(NovaKWinBridge
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_BINARY_DIR}
)

target_link_libraries(NovaKWinBridge
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::DBus
        Qt6::Quick
        Qt6::WaylandCompositor
        Qt6::WaylandCompositorXdgShell
        ${WAYLAND_SERVER_LIBRARY}
)

nova_apply_compiler_options(NovaKWinBridge)

if(NOVA_INSTALL_DEVEL)
    install(TARGETS NovaKWinBridge ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
    install(
        FILES
            include/nova/compositor/AppMenuProtocol.h
            include/nova/compositor/DesktopAppScanner.h
            include/nova/compositor/DisplayModel.h
            include/nova/compositor/KWinDBusClient.h
            include/nova/compositor/NovaWaylandServer.h
            include/nova/compositor/WaylandWindowModel.h
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/nova/compositor"
    )
endif()
