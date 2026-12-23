add_executable(forest-greeter
    main.cpp
    greetdclient.cpp
    greeter.cpp
    userlistmodel.cpp
    sessionlistmodel.cpp
    userselectview.cpp
    passwordview.cpp
    sessionselectview.cpp
    greetdclient.h
    greeter.h
    userlistmodel.h
    sessionlistmodel.h
    userselectview.h
    passwordview.h
    sessionselectview.h
)

target_link_libraries(forest-greeter PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6Xdg
    flogger
    fstyleloader
    loginui
    idlepower
    layeroverlay
    LayerShellQt::Interface
)

install(TARGETS forest-greeter RUNTIME DESTINATION bin COMPONENT greeter)
