add_library(system-settings MODULE
    aboutpage.cpp
    cursorthemesettings.cpp
    forestthemesettings.cpp
    hardwareinfo.cpp
    hardwarepage.cpp
    iconthemesettings.cpp
    loginsettings.cpp
    systemsettings.cpp
    displays/arrangementcanvas.cpp
    displays/displayspage.cpp
    displays/nightlightpage.cpp
    aboutpage.h
    cursorthemesettings.h
    forestthemesettings.h
    hardwareinfo.h
    hardwarepage.h
    iconthemesettings.h
    wideicondelegate.h
    loginsettings.h
    systemsettings.h
    displays/arrangementcanvas.h
    displays/displayspage.h
    displays/nightlightpage.h
)

target_compile_definitions(system-settings PRIVATE PLUG_LIBRARY QT_DEPRECATED_WARNINGS FOREST_VERSION="${PROJECT_VERSION}")

target_link_libraries(system-settings PRIVATE
    Qt6::Widgets Qt6::DBus
    PkgConfig::XCURSOR
    PkgConfig::UDEV
)
forest_link_pluginutills(system-settings)
forest_link_settings_widgets(system-settings)
forest_link_miscutills(system-settings)
forest_link_outputs(system-settings)
forest_link_fstyleloader(system-settings)

install(TARGETS system-settings LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest/settings)
