qt_add_library(NovaTerminalLib STATIC
    src/PtySession.cpp
    src/PtySession.h
    src/TerminalController.cpp
    src/TerminalController.h
)

target_include_directories(NovaTerminalLib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

target_link_libraries(NovaTerminalLib
    PUBLIC
        Qt6::Core
        Qt6::Gui
        NovaAppKit
        util
)

nova_apply_compiler_options(NovaTerminalLib)

qt_add_executable(nova-terminal
    src/main.cpp
)

qt_add_qml_module(nova-terminal
    URI Nova.Terminal
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/Terminal"
    QML_FILES
        qml/Main.qml
)

target_link_libraries(nova-terminal
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::QuickControls2
        NovaDesignSystem
        NovaDesignSystemplugin
        NovaAppKit
        NovaAppKitplugin
        NovaTerminalLib
)

nova_apply_compiler_options(nova-terminal)

install(TARGETS nova-terminal RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
nova_install_qml_module("Nova/Terminal")
install(FILES nova-terminal.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
