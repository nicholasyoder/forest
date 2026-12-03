add_library(clipboard MODULE
    clipboardplugin.cpp
    clipboardplugin.h
    clipboardpopup.cpp
    clipboardpopup.h
)

target_compile_definitions(clipboard PRIVATE PLUG_LIBRARY QT_DEPRECATED_WARNINGS)

target_link_libraries(clipboard PRIVATE Qt6::Widgets Qt6::DBus)
forest_link_panel_library(clipboard)
forest_link_miscutills(clipboard)
forest_link_activation(clipboard)
forest_link_clipboard(clipboard)

install(TARGETS clipboard LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest/panel)

forest_add_applet_settings(clipboard
    clipboardsettings.cpp
    clipboardsettings.h
)
forest_link_clipboard(clipboard-settings)
