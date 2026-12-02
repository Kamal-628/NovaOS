add_subdirectory(unit)
add_subdirectory(wayland)

find_package(Qt6 6.5 QUIET COMPONENTS QuickTest)
if(Qt6QuickTest_FOUND)
    add_subdirectory(qml)
else()
    message(STATUS "Qt6QuickTest not found; skipping QML QuickTest targets")
endif()
