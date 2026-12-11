add_executable(xdg-desktop-portal-forest
    main.cpp
    settingsportal.cpp
    settingsportal.h
)

target_link_libraries(xdg-desktop-portal-forest PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
    ForestTheme::ForestTheme
)
forest_link_flogger(xdg-desktop-portal-forest)

install(TARGETS xdg-desktop-portal-forest RUNTIME DESTINATION ${CMAKE_INSTALL_LIBEXECDIR})

install(FILES forest.portal DESTINATION ${CMAKE_INSTALL_DATADIR}/xdg-desktop-portal/portals)

configure_file(org.freedesktop.impl.portal.desktop.forest.service.in
               ${CMAKE_CURRENT_BINARY_DIR}/org.freedesktop.impl.portal.desktop.forest.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/org.freedesktop.impl.portal.desktop.forest.service
        DESTINATION ${CMAKE_INSTALL_DATADIR}/dbus-1/services)

configure_file(xdg-desktop-portal-forest.service.in
               ${CMAKE_CURRENT_BINARY_DIR}/xdg-desktop-portal-forest.service @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/xdg-desktop-portal-forest.service
        DESTINATION lib/systemd/user)
