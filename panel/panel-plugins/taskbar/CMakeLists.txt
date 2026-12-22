# Libraries separate from the applet module, so the tests can link them.
add_library(taskbar-model STATIC
    launcherentries.cpp
    launcherentries.h
    recentfiles.cpp
    recentfiles.h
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
target_link_libraries(taskbar-model PUBLIC toplevels appindex Qt6::Core Qt6::DBus)

add_library(taskbar-widgets STATIC
    taskbarapplet.cpp
    taskbarbutton.cpp
    taskbarpreview.cpp
    taskbarapplet.h
    taskbarbutton.h
    taskbarpreview.h
)
set_target_properties(taskbar-widgets PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(taskbar-widgets PUBLIC taskbar-model panel-library Qt6::Widgets)

forest_add_panel_applet(taskbar
    SOURCES
        taskbarfactory.cpp
        taskbarfactory.h
    LIBS
        taskbar-widgets
)

forest_add_applet_settings(taskbar
    SOURCES
        taskbarsettings.cpp
        taskbarsettings.h
        taskbarconfig.h
)
