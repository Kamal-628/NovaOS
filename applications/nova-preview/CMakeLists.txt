qt_add_library(NovaPreviewLib STATIC
    src/PreviewController.cpp
    src/PreviewController.h
)

target_include_directories(NovaPreviewLib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
)

target_link_libraries(NovaPreviewLib
    PUBLIC
        Qt6::Core
        Qt6::Gui
        NovaAppKit
)

nova_apply_compiler_options(NovaPreviewLib)

qt_add_executable(nova-preview
    src/main.cpp
)

qt_add_qml_module(nova-preview
    URI Nova.Preview
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/Preview"
    QML_FILES
        qml/Main.qml
)

target_link_libraries(nova-preview
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::QuickControls2
        NovaDesignSystem
        NovaDesignSystemplugin
        NovaAppKit
        NovaAppKitplugin
        NovaPreviewLib
)

nova_apply_compiler_options(nova-preview)

install(TARGETS nova-preview RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
nova_install_qml_module("Nova/Preview")
install(FILES nova-preview.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
