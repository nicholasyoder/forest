# Separate from the applet module so the tests can link it.
add_library(taskbar-model STATIC
    taskbarmodel.cpp
    taskbarview.cpp
    toplevelwindow.cpp
    taskbarconfig.h
    taskbarmodel.h
    taskbarview.h
    taskbarwindow.h
    toplevelwindow.h
)
set_target_properties(taskbar-model PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(taskbar-model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(taskbar-model PUBLIC toplevels appindex Qt6::Core)
