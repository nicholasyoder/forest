forest_add_panel_applet(clipboard
    SOURCES
        clipboardplugin.cpp
        clipboardplugin.h
        clipboardpopup.cpp
        clipboardpopup.h
    LIBS
        forestbus
        clipboard_shared
)

forest_add_applet_settings(clipboard
    SOURCES
        clipboardsettings.cpp
        clipboardsettings.h
    LIBS
        clipboard_shared
)
