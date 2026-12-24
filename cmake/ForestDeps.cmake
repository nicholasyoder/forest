# ForestDeps.cmake - CMake helpers for Forest plugins and Wayland protocols

# forest_generate_wayland_protocol_client(target xml_path)
# Generates and adds Qt Wayland client bindings for a protocol XML and links Qt6::WaylandClient.
function(forest_generate_wayland_protocol_client target xml_path)
    qt6_generate_wayland_protocol_client_sources(${target} FILES ${xml_path})
    target_link_libraries(${target} PRIVATE Qt6::WaylandClient)
endfunction()

# forest_add_app_plugin(name SOURCES ... [LIBS ...])
# Adds an app plugin module installed into <libdir>/forest.
function(forest_add_app_plugin name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS" ${ARGN})
    add_library(${name} MODULE ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE Qt6::Widgets pluginutills ${ARG_LIBS})
    install(TARGETS ${name} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest)
endfunction()

# forest_add_panel_applet(name SOURCES ... [LIBS ...])
# Adds a panel applet module installed into <libdir>/forest/panel.
function(forest_add_panel_applet name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS" ${ARGN})
    add_library(${name} MODULE ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE Qt6::Widgets panel-library ${ARG_LIBS})
    install(TARGETS ${name} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest/panel)
endfunction()

# forest_add_settings_plugin(name SOURCES ... [LIBS ...])
# Adds a settings plugin module installed into <libdir>/forest/settings.
function(forest_add_settings_plugin name)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS" ${ARGN})
    add_library(${name} MODULE ${ARG_SOURCES})
    target_link_libraries(${name} PRIVATE Qt6::Widgets pluginutills settings-widgets ${ARG_LIBS})
    install(TARGETS ${name} LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/forest/settings)
    set_property(GLOBAL APPEND PROPERTY FOREST_SETTINGS_PLUGINS ${name}) # for settings_pages_test
endfunction()

# forest_add_applet_settings(applet SOURCES ... [LIBS ...])
# Adds the <applet>-settings module, installed beside the other settings plugins.
function(forest_add_applet_settings applet)
    forest_add_settings_plugin(${applet}-settings ${ARGN})
    target_link_libraries(${applet}-settings PRIVATE panelconfig)
endfunction()
