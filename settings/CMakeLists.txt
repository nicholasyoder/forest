add_subdirectory(widgets)

add_executable(forest-settings
    main.cpp
    settingsmanager.cpp
    settingsmanager.h
)

target_link_libraries(forest-settings PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus
    pluginutills
    flogger
    fstyleloader
    activation
    menuanchor
    settings-widgets
    panelconfig
    forestbus
)

install(TARGETS forest-settings RUNTIME DESTINATION bin)
