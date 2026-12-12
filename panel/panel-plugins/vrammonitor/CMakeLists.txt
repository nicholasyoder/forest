forest_add_panel_applet(vrammonitor
    SOURCES
        vrammon.cpp
        vrammon.h
        vrampopup.cpp
        vrampopup.h
        vrammonitorconfig.h
    LIBS
        colorconfig
        gpumetrics
)

forest_add_applet_settings(vrammonitor
    SOURCES
        vrammonitorsettings.cpp
        vrammonitorsettings.h
        vrammonitorconfig.h
    LIBS
        gpumetrics
)
target_include_directories(vrammonitor-settings PRIVATE ${CMAKE_SOURCE_DIR}/panel/panel-library)
