add_library(appindex STATIC
    appindex.cpp
    execcommand.cpp
    appindex.h
    execcommand.h
)

set_target_properties(appindex PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(appindex PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(appindex PUBLIC Qt6::Core Qt6::Gui Qt6Xdg)
