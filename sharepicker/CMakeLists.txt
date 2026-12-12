add_executable(forest-share-picker
    main.cpp
    sharepicker.cpp
    sharepicker.h
)

target_link_libraries(forest-share-picker PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::WaylandClient
    toplevels
    flogger
    fstyleloader
)

install(TARGETS forest-share-picker DESTINATION bin)
