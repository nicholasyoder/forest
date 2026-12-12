add_executable(forest-session
    main.cpp
    sessionapp.cpp
    sessionapp.h
    supervisedprocess.cpp
    supervisedprocess.h
)

target_link_libraries(forest-session PRIVATE
    Qt6::Core Qt6::DBus Qt6Xdg
    sessionconfig
    flogger
    sessionenv
)

install(TARGETS forest-session RUNTIME DESTINATION bin)
