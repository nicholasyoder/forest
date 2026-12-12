add_executable(forest-logout
    iconbutton.cpp
    main.cpp
    logout.cpp
    iconbutton.h
    logout.h
)

target_link_libraries(forest-logout PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus
    flogger
    fstyleloader
    LayerShellQt::Interface
    layeroverlay
    screentracker
)

install(TARGETS forest-logout RUNTIME DESTINATION bin)
