forest_add_panel_applet(cpumonitor
    SOURCES
        cpumon.cpp
        cpumon.h
        cpupopup.cpp
        cpupopup.h
        cpumonitorconfig.h
    LIBS
        colorconfig
)

forest_add_applet_settings(cpumonitor
    SOURCES
        cpumonitorsettings.cpp
        cpumonitorsettings.h
        cpumonitorconfig.h
)
target_include_directories(cpumonitor-settings PRIVATE ${CMAKE_SOURCE_DIR}/panel/panel-library)
