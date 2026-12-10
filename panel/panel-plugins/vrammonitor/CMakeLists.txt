add_library(vrammonitor MODULE
    vrammon.cpp
    vrammon.h
    vrampopup.cpp
    vrampopup.h
    vrammonitorconfig.h
)

target_compile_definitions(vrammonitor PRIVATE PLUG_LIBRARY QT_DEPRECATED_WARNINGS)

target_link_libraries(vrammonitor PRIVATE Qt6::Widgets Qt6::DBus)
forest_link_panel_library(vrammonitor)
forest_link_miscutills(vrammonitor)
forest_link_gpumetrics(vrammonitor)

install(TARGETS vrammonitor LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest/panel)

forest_add_applet_settings(vrammonitor
    vrammonitorsettings.cpp
    vrammonitorsettings.h
    vrammonitorconfig.h
)
target_include_directories(vrammonitor-settings PRIVATE ${CMAKE_SOURCE_DIR}/panel/panel-library)
forest_link_gpumetrics(vrammonitor-settings)
