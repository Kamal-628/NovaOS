qt_add_library(NovaFinderLib STATIC
    src/FinderController.cpp
    src/FinderController.h
)

target_include_directories(NovaFinderLib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

target_link_libraries(NovaFinderLib
    PUBLIC
        Qt6::Core
        Qt6::Gui
        NovaAppKit
)

nova_apply_compiler_options(NovaFinderLib)

qt_add_executable(nova-finder
    src/main.cpp
)

qt_add_qml_module(nova-finder
    URI Nova.Finder
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/Finder"
    QML_FILES
        qml/Main.qml
)

target_link_libraries(nova-finder
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::QuickControls2
        NovaDesignSystem
        NovaDesignSystemplugin
        NovaAppKit
        NovaAppKitplugin
        NovaFinderLib
)

nova_apply_compiler_options(nova-finder)

install(TARGETS nova-finder RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
nova_install_qml_module("Nova/Finder")
install(FILES nova-finder.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
