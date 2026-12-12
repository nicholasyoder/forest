add_library(sessionconfig INTERFACE)
target_include_directories(sessionconfig INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(sessionconfig INTERFACE Qt6::Core)

add_subdirectory(session-app)
add_subdirectory(session-settings)
