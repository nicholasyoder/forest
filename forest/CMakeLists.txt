add_executable(forest
    main.cpp
    forest.cpp
    settings_upgrade_manager.cpp
    forest.h
    settings_upgrade_manager.h
)

target_include_directories(forest PRIVATE
    ${CMAKE_SOURCE_DIR}/panel/panel-library
    ${CMAKE_SOURCE_DIR}/panel/panel-plugins/taskbar
)

target_link_libraries(forest PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus
    pluginutills
    flogger
    fstyleloader
    LayerShellQt::Interface
    layeroverlay
    menuanchor
    hotkeyconfig
    forestbus
    sessionenv
    appindex
)

install(TARGETS forest RUNTIME DESTINATION bin)
