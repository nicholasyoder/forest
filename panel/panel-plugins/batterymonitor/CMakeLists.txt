add_library(batterymonitor MODULE
    batteryconfig.h
    batterymonitor.cpp
    batterymonitor.h
    batterypopup.cpp
    batterypopup.h
    upowerbackend.cpp
    upowerbackend.h
)

target_compile_definitions(batterymonitor PRIVATE PLUG_LIBRARY QT_DEPRECATED_WARNINGS)

target_link_libraries(batterymonitor PRIVATE Qt6::Widgets Qt6::DBus)
forest_link_panel_library(batterymonitor)
forest_link_miscutills(batterymonitor)

install(TARGETS batterymonitor LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest/panel)

forest_add_applet_settings(batterymonitor
    batteryconfig.h
    batterysettings.cpp
    batterysettings.h
)
