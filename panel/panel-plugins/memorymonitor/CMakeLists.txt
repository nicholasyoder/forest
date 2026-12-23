forest_add_panel_applet(memorymonitor
    SOURCES
        memmon.cpp
        memmon.h
        memorypopup.cpp
        memorypopup.h
        memorymonitorconfig.h
    LIBS
        colorconfig
)

forest_add_applet_settings(memorymonitor
    SOURCES
        memorymonitorsettings.cpp
        memorymonitorsettings.h
        memorymonitorconfig.h
)
