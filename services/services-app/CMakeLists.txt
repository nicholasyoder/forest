add_library(services-app MODULE
    services.cpp
    hotkeys/foresthotkeys.cpp
    hotkeys/hotkey.cpp
    hotkeys/globalshortcutsportal.cpp
    notifications/notify.cpp
    notifications/notifyadapter.cpp
    notifications/notifyhelpers.cpp
    notifications/notifypopup.cpp
    polkit/polkitagent.cpp
    polkit/polkitdialog.cpp
    showdesktop/showdesktop.cpp
    systemtray/statusnotifierwatcher.cpp
    displays/displays.cpp
    displays/confirmcards.cpp
    brightness/brightnessservice.cpp
    nightlight/nightlight.cpp
    mounts/mountsservice.cpp
    mounts/giomountprovider.cpp
    mounts/sshfsmountprovider.cpp
    mounts/mountauthdialog.cpp
    volume/audiodevice.cpp
    volume/audioengine.cpp
    volume/pulseaudioengine.cpp
    volume/volumeservice.cpp
    clipboard/datacontrolclient.cpp
    clipboard/clipboardservice.cpp
    crashrecovery/crashincident.cpp
    crashrecovery/crashrecovery.cpp
    services.h
    hotkeys/foresthotkeys.h
    hotkeys/hotkey.h
    hotkeys/globalshortcutsportal.h
    notifications/notify.h
    notifications/notifyadapter.h
    notifications/notifyhelpers.h
    notifications/notifypopup.h
    polkit/polkitagent.h
    polkit/polkitdialog.h
    polkit/polkitdialog.ui
    showdesktop/showdesktop.h
    systemtray/statusnotifierwatcher.h
    displays/displays.h
    displays/confirmcards.h
    brightness/brightnessservice.h
    nightlight/nightlight.h
    mounts/mountprovider.h
    mounts/mountsservice.h
    mounts/giomountprovider.h
    mounts/sshfsmountprovider.h
    mounts/mountauthdialog.h
    volume/audiodevice.h
    volume/audioengine.h
    volume/pulseaudioengine.h
    volume/volumeservice.h
    clipboard/datacontrolclient.h
    clipboard/clipboardservice.h
    crashrecovery/crashincident.h
    crashrecovery/crashrecovery.h
)

forest_generate_wayland_protocol_client(services-app
    ${CMAKE_SOURCE_DIR}/protocol/wlr-gamma-control-unstable-v1.xml)
forest_generate_wayland_protocol_client(services-app
    ${CMAKE_SOURCE_DIR}/protocol/ext-data-control-v1.xml)
forest_generate_wayland_protocol_client(services-app
    ${CMAKE_SOURCE_DIR}/protocol/wlr-data-control-unstable-v1.xml)

target_compile_definitions(services-app PRIVATE PLUG_LIBRARY QT_DEPRECATED_WARNINGS FOREST_VERSION="${PROJECT_VERSION}")

target_include_directories(services-app PRIVATE
    ${CMAKE_SOURCE_DIR}/library
)

target_link_libraries(services-app PRIVATE
    Qt6::Widgets Qt6::DBus
    PkgConfig::POLKIT_QT6
    PkgConfig::XKBCOMMON
    PkgConfig::GIO
    PkgConfig::PULSEAUDIO
    PkgConfig::UDEV
    PkgConfig::WAYLAND_CLIENT
    Qt6Xdg
)

forest_link_miscutills(services-app)
forest_link_layershellqt(services-app)
forest_link_toplevels(services-app)
forest_link_outputs(services-app)
forest_link_hotkeyconfig(services-app)
forest_link_activation(services-app)
forest_link_mounts(services-app)
forest_link_volume(services-app)
forest_link_clipboard(services-app)

install(TARGETS services-app LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest)
