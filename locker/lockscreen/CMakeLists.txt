add_executable(forest-lockscreen
    main.cpp
    lockscreen.cpp
    lockscreenhotkeys.cpp
    pamauth.cpp
    lockscreen.h
    lockscreenhotkeys.h
    pamauth.h
)

target_include_directories(forest-lockscreen PRIVATE ${PAM_INCLUDE_DIR})
target_link_libraries(forest-lockscreen PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets
    ${PAM_LIBRARY}
    sessionlock
    flogger
    fstyleloader
    signalutil
    loginui
    hotkeyconfig
)

install(TARGETS forest-lockscreen RUNTIME DESTINATION bin)
