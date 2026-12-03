add_library(volume MODULE
    fvolume.cpp
    fvolume.h
    volumepopup.cpp
    volumepopup.h
)

target_compile_definitions(volume PRIVATE PLUG_LIBRARY QT_DEPRECATED_WARNINGS)

target_link_libraries(volume PRIVATE Qt6::Widgets Qt6::DBus Qt6Xdg)
forest_link_panel_library(volume)
forest_link_volume(volume)
forest_link_forestbus(volume)

install(TARGETS volume LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest/panel)

forest_add_applet_settings(volume
    volumesettings.cpp
    volumesettings.h
)
forest_link_volume(volume-settings)
