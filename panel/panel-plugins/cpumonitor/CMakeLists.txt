add_library(cpumonitor MODULE
    cpumon.cpp
    cpumon.h
    cpupopup.cpp
    cpupopup.h
    cpumonitorconfig.h
)

target_compile_definitions(cpumonitor PRIVATE PLUG_LIBRARY QT_DEPRECATED_WARNINGS)

target_link_libraries(cpumonitor PRIVATE Qt6::Widgets Qt6::DBus)
forest_link_panel_library(cpumonitor)
forest_link_miscutills(cpumonitor)

install(TARGETS cpumonitor LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest/panel)

forest_add_applet_settings(cpumonitor
    cpumonitorsettings.cpp
    cpumonitorsettings.h
    cpumonitorconfig.h
)
target_include_directories(cpumonitor-settings PRIVATE ${CMAKE_SOURCE_DIR}/panel/panel-library)
