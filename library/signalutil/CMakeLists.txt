add_library(signalutil INTERFACE)

target_include_directories(signalutil INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(signalutil INTERFACE Qt6::Core)
