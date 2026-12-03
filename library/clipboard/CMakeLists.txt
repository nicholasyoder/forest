add_library(clipboard_shared STATIC
    clipboardconfig.h
    clipboarditem.cpp
    clipboarditem.h
)

set_target_properties(clipboard_shared PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(clipboard_shared PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(clipboard_shared PUBLIC Qt6::Core)
