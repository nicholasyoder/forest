add_library(gpumetrics STATIC
    gpumetrics.cpp
    gpumetrics.h
)

target_include_directories(gpumetrics PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gpumetrics PUBLIC Qt6::Core PRIVATE PkgConfig::UDEV ${CMAKE_DL_LIBS})
set_target_properties(gpumetrics PROPERTIES POSITION_INDEPENDENT_CODE ON)
