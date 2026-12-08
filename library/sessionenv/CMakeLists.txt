add_library(sessionenv STATIC
    sessionenv.cpp
    sessionenv.h
)

set_target_properties(sessionenv PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_include_directories(sessionenv PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(sessionenv
    PUBLIC Qt6::Core Qt6::DBus
)
