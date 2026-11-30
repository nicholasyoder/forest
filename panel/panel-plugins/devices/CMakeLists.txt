add_library(devices MODULE
    devicesconfig.h
    devicesplugin.cpp
    devicesplugin.h
    devicespopup.cpp
    devicespopup.h
)

target_compile_definitions(devices PRIVATE PLUG_LIBRARY QT_DEPRECATED_WARNINGS)

target_link_libraries(devices PRIVATE Qt6::Widgets Qt6::DBus)
forest_link_panel_library(devices)
forest_link_miscutills(devices)
forest_link_activation(devices)
forest_link_mounts(devices)

install(TARGETS devices LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest/panel)

forest_add_applet_settings(devices
    devicessettings.cpp
    devicessettings.h
    devicesconfig.h
)
forest_link_mounts(devices-settings)
