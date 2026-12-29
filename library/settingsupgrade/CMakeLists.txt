add_library(settingsupgrade STATIC
    settings_upgrade_manager.cpp
    settings_upgrade_manager.h
)

set_target_properties(settingsupgrade PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(settingsupgrade PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(settingsupgrade PRIVATE
    ${CMAKE_SOURCE_DIR}/panel/panel-library
    ${CMAKE_SOURCE_DIR}/panel/panel-plugins/taskbar
)
target_link_libraries(settingsupgrade
    PUBLIC Qt6::Core
    PRIVATE appindex hotkeyconfig forestbus
)
