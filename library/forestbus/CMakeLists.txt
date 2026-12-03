add_library(forestbus INTERFACE)

target_include_directories(forestbus INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(forestbus INTERFACE Qt6::Core Qt6::DBus)
