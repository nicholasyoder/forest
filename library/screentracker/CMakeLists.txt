add_library(screentracker STATIC
    screentracker.cpp
    screentracker.h
)

set_target_properties(screentracker PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(screentracker PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(screentracker
    PUBLIC Qt6::Core Qt6::Gui
    PRIVATE Qt6::GuiPrivate Qt6::DBus forestbus outputs
)
