# Header-only: Panel.conf's codec and the panel settings pages, for code that isn't an applet.
add_library(panelconfig INTERFACE)
target_include_directories(panelconfig INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(panelconfig INTERFACE pluginutills)

add_library(panel-library STATIC
    panelbutton.cpp
    panelanchor.cpp
    popupscale.cpp
    popupwidgets.cpp
    styleproperties.cpp
    graphwidget.cpp
    graphmonitor.cpp
    panelpluginterface.h
    popup.h
    popupscale.h
    popupwidgets.h
    panelanchor.h
    panelconfig.h
    panelpages.h
    panelbutton.h
    panelseparator.h
    styleproperties.h
    graphwidget.h
    graphmonitor.h
    graphmonitorconfig.h
    graphmonitorsettings.h
)

set_target_properties(panel-library PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(panel-library PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(panel-library
    PUBLIC Qt6::Core Qt6::Gui Qt6::Widgets Qt6Xdg menuanchor activation panelconfig pluginutills
    PRIVATE colorconfig
)

