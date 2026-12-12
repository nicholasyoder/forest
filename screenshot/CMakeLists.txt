add_executable(forest-screenshot
    main.cpp
    capturecore.cpp
    clipboard.cpp
    picker.cpp
    launcher.cpp
    capturecore.h
    clipboard.h
    picker.h
    launcher.h
)

forest_generate_wayland_protocol_client(forest-screenshot
    ${CMAKE_SOURCE_DIR}/protocol/wlr-data-control-unstable-v1.xml)
forest_generate_wayland_protocol_client(forest-screenshot
    ${CMAKE_SOURCE_DIR}/protocol/ext-data-control-v1.xml)

target_link_libraries(forest-screenshot PRIVATE
    Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus Qt6::WaylandClient Qt6::WaylandClientPrivate
    toplevels
    flogger
    fstyleloader
    LayerShellQt::Interface
)

install(TARGETS forest-screenshot DESTINATION bin)
