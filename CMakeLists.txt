cmake_minimum_required(VERSION 3.22)

project(NovaOS
    VERSION 0.1.0
    DESCRIPTION "Nova OS Desktop Shell, Design System, and Native Applications"
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)

option(NOVA_BUILD_TESTS "Build Nova OS C++ unit tests and QML QuickTests" ON)
option(NOVA_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)
option(NOVA_USE_BUILD_TREE_PATHS "Allow compile-time build and source tree fallback paths" ON)
option(NOVA_INSTALL_DEVEL "Install static libraries and C++ headers for development" OFF)

set(NOVA_INSTALL_QMLDIR "${CMAKE_INSTALL_LIBDIR}/qt6/qml"
    CACHE STRING "Installation directory for Nova QML modules relative to CMAKE_INSTALL_PREFIX")

find_package(Qt6 6.5 REQUIRED COMPONENTS
    Core
    Gui
    DBus
    Quick
    QuickControls2
    QuickDialogs2
    QuickEffects
    Svg
    WaylandCompositor
    WaylandCompositorXdgShell
)
qt_standard_project_setup(REQUIRES 6.5)
if(COMMAND qt_policy)
    qt_policy(SET QTP0004 NEW)
endif()

function(nova_apply_compiler_options target_name)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target_name} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            $<$<BOOL:${NOVA_WARNINGS_AS_ERRORS}>:-Werror>
        )
    endif()
endfunction()

function(nova_install_qml_module module_rel_path)
    install(
        DIRECTORY "${CMAKE_BINARY_DIR}/qml/${module_rel_path}/"
        DESTINATION "${NOVA_INSTALL_QMLDIR}/${module_rel_path}"
        PATTERN "*.a" EXCLUDE
        PATTERN "*_qml_module_dir_map.qrc" EXCLUDE
        PATTERN "CMakeFiles" EXCLUDE
    )
endfunction()

add_subdirectory(design-system)
add_subdirectory(desktop)
add_subdirectory(applications)
add_subdirectory(integration)

set(NOVA_INSTALL_SYSCONFDIR "${CMAKE_INSTALL_SYSCONFDIR}")
if(CMAKE_INSTALL_PREFIX STREQUAL "/usr" AND NOVA_INSTALL_SYSCONFDIR STREQUAL "etc")
    set(NOVA_INSTALL_SYSCONFDIR "/etc")
endif()

install(
    FILES
        installer/config/nova-installer.conf
    DESTINATION "${NOVA_INSTALL_SYSCONFDIR}/anaconda/conf.d"
    RENAME "90-nova-installer.conf"
)

install(
    FILES
        installer/profiles/nova-default.conf
    DESTINATION "${NOVA_INSTALL_SYSCONFDIR}/anaconda/profile.d"
    RENAME "nova.conf"
)

install(
    FILES
        installer/profiles/install-profiles.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/novaos/installer"
)

install(
    FILES
        installer/branding/nova-branding.css
    DESTINATION "${CMAKE_INSTALL_DATADIR}/cockpit/branding/nova"
    RENAME "branding.css"
)

install(
    FILES
        branding/icons/nova-logo.svg
    DESTINATION "${CMAKE_INSTALL_DATADIR}/cockpit/branding/nova"
    RENAME "logo.svg"
)

install(
    PROGRAMS
        installer/anaconda/nova-webui-opener
    DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/anaconda"
)

install(
    FILES
        docs/ARCHITECTURE.md
        docs/DEPENDENCIES.md
        docs/FEATURE_MATRIX.md
        docs/ROADMAP.md
        docs/TESTING.md
        branding/README.md
    DESTINATION "${CMAKE_INSTALL_DOCDIR}"
)

if(NOVA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
