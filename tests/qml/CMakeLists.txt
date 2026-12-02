qt_add_executable(nova_qml_tests
    main.cpp
)

target_link_libraries(nova_qml_tests
    PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Quick
        Qt6::QuickTest
        NovaDesignSystem
        NovaDesignSystemplugin
        NovaAppKit
        NovaAppKitplugin
        NovaDock
        NovaDockplugin
        NovaLaunchpad
        NovaLaunchpadplugin
)

nova_apply_compiler_options(nova_qml_tests)

add_test(
    NAME nova_qml_tests
    COMMAND nova_qml_tests -input "${CMAKE_CURRENT_SOURCE_DIR}"
)
set_tests_properties(nova_qml_tests PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QML_DISABLE_DISK_CACHE=1"
)
