add_library(mounts STATIC
    mountitem.cpp
    mountitem.h
    mountsconfig.cpp
    mountsconfig.h
    transferlock.cpp
    transferlock.h
)

set_target_properties(mounts PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(mounts PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(mounts PUBLIC Qt6::Core)
