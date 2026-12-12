add_library(colorconfig STATIC
    colorconfig.cpp
    colorconfig.h
)

set_target_properties(colorconfig PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(colorconfig PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(colorconfig PUBLIC Qt6::Core Qt6::Gui)
