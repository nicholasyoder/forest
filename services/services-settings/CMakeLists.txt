add_library(services-settings MODULE
    hotkeys/edithotkeywidget.cpp
    hotkeys/hotkeysettings.cpp
    notifications/notificationssettings.cpp
    clipboard/clipboardservicesettings.cpp
    servicessettings.cpp
    hotkeys/edithotkeywidget.h
    hotkeys/hotkeysettings.h
    notifications/notificationssettings.h
    clipboard/clipboardservicesettings.h
    servicessettings.h
    hotkeys/edithotkeywidget.ui
)

target_compile_definitions(services-settings PRIVATE PLUG_LIBRARY QT_DEPRECATED_WARNINGS)

target_link_libraries(services-settings PRIVATE Qt6::Widgets Qt6::DBus)
forest_link_pluginutills(services-settings)
forest_link_miscutills(services-settings)
forest_link_settings_widgets(services-settings)
forest_link_outputs(services-settings)
forest_link_hotkeyconfig(services-settings)
forest_link_clipboard(services-settings)

install(TARGETS services-settings LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest/settings)
