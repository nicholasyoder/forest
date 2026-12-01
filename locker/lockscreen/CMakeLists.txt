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
target_link_libraries(forest-lockscreen PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets ${PAM_LIBRARY} sessionlock)
forest_link_flogger(forest-lockscreen)
forest_link_fstyleloader(forest-lockscreen)
forest_link_miscutills(forest-lockscreen)
forest_link_loginui(forest-lockscreen)
forest_link_hotkeyconfig(forest-lockscreen)

install(TARGETS forest-lockscreen RUNTIME DESTINATION bin)
