qt_add_library(NovaDock STATIC)

qt_add_qml_module(NovaDock
    URI Nova.Dock
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/qml/Nova/Dock"
    SOURCES
        include/nova/dock/DockModel.h
        src/DockModel.cpp
    QML_FILES
        qml/FloatingDock.qml
)

target_include_directories(NovaDock
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include/nova/dock
)

target_link_libraries(NovaDock
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        NovaDesignSystem
        NovaKWinBridge
)

nova_apply_compiler_options(NovaDock)

nova_install_qml_module("Nova/Dock")

if(NOVA_INSTALL_DEVEL)
    install(TARGETS NovaDock ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
    install(
        FILES include/nova/dock/DockModel.h
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/nova/dock"
    )
endif()
