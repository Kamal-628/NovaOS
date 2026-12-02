qt_add_library(NovaDesignSystem STATIC)

qt_add_qml_module(NovaDesignSystem
    URI Nova.DesignSystem
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/DesignSystem"
    SOURCES
        include/nova/designsystem/NovaTheme.h
        src/NovaTheme.cpp
    QML_FILES
        qml/NovaGlassSurface.qml
        qml/NovaButton.qml
        qml/NovaWindowFrame.qml
        qml/NovaMenuBarItem.qml
        qml/NovaTextField.qml
        qml/NovaCard.qml
)

target_include_directories(NovaDesignSystem
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include/nova/designsystem
)

target_link_libraries(NovaDesignSystem
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::QuickControls2
)

nova_apply_compiler_options(NovaDesignSystem)
