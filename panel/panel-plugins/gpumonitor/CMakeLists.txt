forest_add_panel_applet(gpumonitor
    SOURCES
        gpumon.cpp
        gpumon.h
        gpupopup.cpp
        gpupopup.h
        gpumonitorconfig.h
    LIBS
        colorconfig
        gpumetrics
)

forest_add_applet_settings(gpumonitor
    SOURCES
        gpumonitorsettings.cpp
        gpumonitorsettings.h
        gpumonitorconfig.h
    LIBS
        gpumetrics
)
target_include_directories(gpumonitor-settings PRIVATE ${CMAKE_SOURCE_DIR}/panel/panel-library)
