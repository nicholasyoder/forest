forest_add_settings_plugin(services-settings
    SOURCES
        hotkeys/edithotkeywidget.cpp
        hotkeys/hotkeysettings.cpp
        hotkeys/shortcutbutton.cpp
        hotkeys/shortcutsinhibitor.cpp
        notifications/notificationssettings.cpp
        clipboard/clipboardservicesettings.cpp
        servicessettings.cpp
        hotkeys/edithotkeywidget.h
        hotkeys/hotkeysettings.h
        hotkeys/shortcutbutton.h
        hotkeys/shortcutsinhibitor.h
        notifications/notificationssettings.h
        clipboard/clipboardservicesettings.h
        servicessettings.h
        hotkeys/edithotkeywidget.ui
    LIBS
        forestbus
        outputs
        hotkeyconfig
        clipboard_shared
        waylandutil
)

forest_generate_wayland_protocol_client(services-settings
    "${WAYLAND_PROTOCOLS_DATADIR}/unstable/keyboard-shortcuts-inhibit/keyboard-shortcuts-inhibit-unstable-v1.xml")

# Private API (QWaylandWindow::wlSurface): rebuild on every Qt minor bump.
target_link_libraries(services-settings PRIVATE Qt6::WaylandClientPrivate)
# For the promoted widget in edithotkeywidget.ui.
target_include_directories(services-settings PRIVATE hotkeys)
