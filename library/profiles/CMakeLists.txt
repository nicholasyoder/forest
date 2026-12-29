add_library(profiles STATIC
    desktopprofiles.cpp
    desktopprofiles.h
    themeapply.h
)

set_target_properties(profiles PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(profiles PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(profiles PRIVATE
    ${CMAKE_SOURCE_DIR}/desktop
    ${CMAKE_SOURCE_DIR}/panel/panel-library
    ${CMAKE_SOURCE_DIR}/panel/panel-plugins/taskbar
    ${CMAKE_SOURCE_DIR}/panel/panel-plugins/quicklaunch
)
target_compile_definitions(profiles PRIVATE FOREST_VERSION="${PROJECT_VERSION}")
target_link_libraries(profiles
    PUBLIC Qt6::Core Qt6::Gui Qt6::DBus ForestTheme::ForestTheme wallpaper
    PRIVATE settingsupgrade pluginutills fstyleloader forestbus
)
