add_library(idlepower STATIC
    displaypower.cpp
    idletimers.cpp
    displaypower.h
    idletimers.h
)

set_target_properties(idlepower PROPERTIES POSITION_INDEPENDENT_CODE ON)

forest_generate_wayland_protocol_client(idlepower
    "${WAYLAND_PROTOCOLS_DATADIR}/staging/ext-idle-notify/ext-idle-notify-v1.xml")
forest_generate_wayland_protocol_client(idlepower
    ${CMAKE_SOURCE_DIR}/protocol/wlr-output-power-management-unstable-v1.xml)

# WaylandClientPrivate for QWaylandScreen::output() (public only from Qt 6.9).
target_link_libraries(idlepower PUBLIC Qt6::Gui PRIVATE Qt6::WaylandClientPrivate)
target_include_directories(idlepower PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
