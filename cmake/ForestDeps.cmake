# ForestDeps.cmake - Helper functions replacing the qmake .pri include pattern

# forest_link_forestbus(target)
# Links the header-only forestbus target (Forest session D-Bus constants and helpers)
function(forest_link_forestbus target)
    target_link_libraries(${target} PRIVATE forestbus)
endfunction()

# forest_link_miscutills(target)
# Adds include paths and links the miscutills static library
function(forest_link_miscutills target)
    target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/library/miscutills)
    target_link_libraries(${target} PRIVATE miscutills)
endfunction()

# forest_link_pluginutills(target)
# Adds include paths and links the pluginutills static library
function(forest_link_pluginutills target)
    target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/library/pluginutills)
    target_link_libraries(${target} PRIVATE pluginutills)
endfunction()

# forest_link_settings_widgets(target)
# Adds include paths and links the settings-widgets static library
function(forest_link_settings_widgets target)
    target_link_libraries(${target} PRIVATE settings-widgets)
endfunction()

# forest_link_panel_library(target)
# Adds include paths and links the panel-library static library
function(forest_link_panel_library target)
    target_link_libraries(${target} PRIVATE panel-library)
endfunction()

# forest_link_flogger(target)
# Adds include paths and links the flogger static library
function(forest_link_flogger target)
    target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/library/flogger)
    target_link_libraries(${target} PRIVATE flogger)
endfunction()

# forest_link_fstyleloader(target)
# Links the header-only theme loader (fstyleloader + ForestTheme).
function(forest_link_fstyleloader target)
    target_link_libraries(${target} PRIVATE fstyleloader)
endfunction()

# forest_link_layershellqt(target)
# Links the LayerShellQt (wlr-layer-shell-unstable-v1) interface library
function(forest_link_layershellqt target)
    target_link_libraries(${target} PRIVATE LayerShellQt::Interface)
endfunction()

# forest_link_layeroverlay(target)
# Adds include paths and links the layeroverlay static library
function(forest_link_layeroverlay target)
    target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/library/layeroverlay)
    target_link_libraries(${target} PRIVATE layeroverlay)
endfunction()

# forest_link_dbusmenu(target)
# Links the dbusmenu-lxqt library (DBusMenu protocol client, used to render
# a StatusNotifierItem's context menu)
function(forest_link_dbusmenu target)
    target_link_libraries(${target} PRIVATE dbusmenu-lxqt)
endfunction()

# forest_generate_wayland_protocol_client(target xml_path)
# Generates and adds Qt Wayland client bindings for a vendored protocol XML
# (via qt6_generate_wayland_protocol_client_sources) and links Qt6::WaylandClient.
# `target` must already exist (add_library/add_executable called first).
function(forest_generate_wayland_protocol_client target xml_path)
    qt6_generate_wayland_protocol_client_sources(${target} FILES ${xml_path})
    target_link_libraries(${target} PRIVATE Qt6::WaylandClient)
endfunction()

# forest_link_menuanchor(target)
# Links the menuanchor static library (xdg_positioner placement for QMenus)
function(forest_link_menuanchor target)
    target_link_libraries(${target} PRIVATE menuanchor)
endfunction()

# forest_link_loginui(target)
# Links the loginui static library (UI shared by greeter and lockscreen)
function(forest_link_loginui target)
    target_link_libraries(${target} PRIVATE loginui)
endfunction()

# forest_link_fileops(target)
# Links the fileops static library (threaded copy/move/delete/trash + clipboard)
function(forest_link_fileops target)
    target_link_libraries(${target} PRIVATE fileops)
endfunction()

# forest_link_toplevels(target)
# Links the toplevels static library (foreign-toplevel + ext-workspace
# clients and ToplevelTracker)
function(forest_link_toplevels target)
    target_link_libraries(${target} PRIVATE toplevels)
endfunction()

# forest_link_activation(target)
# Links the activation static library (xdg-activation tokens for launches)
function(forest_link_activation target)
    target_link_libraries(${target} PRIVATE activation)
endfunction()

# forest_link_outputs(target)
# Links the outputs static library (wlr-output-management client and
# display profiles)
function(forest_link_outputs target)
    target_link_libraries(${target} PRIVATE outputs)
endfunction()

# forest_link_hotkeyconfig(target)
# Links the hotkeyconfig static library ([hotkeys] DBUS: action and trigger parse/format)
function(forest_link_hotkeyconfig target)
    target_link_libraries(${target} PRIVATE hotkeyconfig)
endfunction()

# forest_link_wallpaper(target)
# Links the wallpaper static library (shared wallpaper config, slideshow source and view)
function(forest_link_wallpaper target)
    target_link_libraries(${target} PRIVATE wallpaper)
endfunction()

# forest_link_mounts(target)
# Links the mounts static library (MountItem JSON codec and D-Bus constants)
function(forest_link_mounts target)
    target_link_libraries(${target} PRIVATE mounts)
endfunction()

# forest_link_volume(target)
# Links the volume_shared static library (VolumeState JSON codec and D-Bus constants)
function(forest_link_volume target)
    target_link_libraries(${target} PRIVATE volume_shared)
endfunction()

# forest_link_clipboard(target)
# Links the clipboard_shared static library (ClipboardItem JSON codec and D-Bus constants)
function(forest_link_clipboard target)
    target_link_libraries(${target} PRIVATE clipboard_shared)
endfunction()

# forest_link_sessionenv(target)
# Links the sessionenv static library (activation-env session marker and cursor env sync)
function(forest_link_sessionenv target)
    target_link_libraries(${target} PRIVATE sessionenv)
endfunction()

# forest_link_gpumetrics(target)
# Links the gpumetrics static library (AMD/NVIDIA/Intel GPU discovery and telemetry)
function(forest_link_gpumetrics target)
    target_link_libraries(${target} PRIVATE gpumetrics)
endfunction()

# forest_add_applet_settings(applet SOURCES...)
# Adds the <applet>-settings module: the applet's settings page, installed
# beside the other settings plugins
function(forest_add_applet_settings applet)
    set(target ${applet}-settings)
    add_library(${target} MODULE ${ARGN})
    target_compile_definitions(${target} PRIVATE PLUG_LIBRARY QT_DEPRECATED_WARNINGS)
    target_link_libraries(${target} PRIVATE Qt6::Widgets Qt6::DBus)
    forest_link_pluginutills(${target})
    forest_link_settings_widgets(${target})
    forest_link_miscutills(${target})
    install(TARGETS ${target} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest/settings)
endfunction()
