add_library(gpumonitor MODULE
    gpumon.cpp
    gpumon.h
    gpupopup.cpp
    gpupopup.h
    gpumonitorconfig.h
)

target_compile_definitions(gpumonitor PRIVATE PLUG_LIBRARY QT_DEPRECATED_WARNINGS)

target_link_libraries(gpumonitor PRIVATE Qt6::Widgets Qt6::DBus)
forest_link_panel_library(gpumonitor)
forest_link_miscutills(gpumonitor)
forest_link_gpumetrics(gpumonitor)

install(TARGETS gpumonitor LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest/panel)

forest_add_applet_settings(gpumonitor
    gpumonitorsettings.cpp
    gpumonitorsettings.h
    gpumonitorconfig.h
)
target_include_directories(gpumonitor-settings PRIVATE ${CMAKE_SOURCE_DIR}/panel/panel-library)
forest_link_gpumetrics(gpumonitor-settings)
