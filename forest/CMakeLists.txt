add_executable(forest
    main.cpp
    forest.cpp
    forest.h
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
    settingsupgrade
)

install(TARGETS forest RUNTIME DESTINATION bin)
