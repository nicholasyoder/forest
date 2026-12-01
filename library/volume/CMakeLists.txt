add_library(volume_shared STATIC
    volumeconfig.h
    volumestate.cpp
    volumestate.h
)

set_target_properties(volume_shared PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(volume_shared PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(volume_shared PUBLIC Qt6::Core)
