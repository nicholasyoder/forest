add_executable(forest-locker
    main.cpp
    locker.cpp
    lockersettings.cpp
    idlewatcher.cpp
    displaypowerservice.cpp
    locksupervisor.cpp
    logind.cpp
    screensaver.cpp
    locker.h
    lockersettings.h
    idlewatcher.h
    displaypowerservice.h
    locksupervisor.h
    logind.h
    screensaver.h
)

target_link_libraries(forest-locker PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus
    flogger
    forestbus
    idlepower
    layeroverlay
    signalutil
    sessionenv
    lockerconfig
)

install(TARGETS forest-locker RUNTIME DESTINATION bin)
