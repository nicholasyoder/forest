# Deterministic replayable fuzz targets for Forest parsers:
#   - fuzz_replay_<name>: built with any compiler and run in CTest over
#     corpus/<name> plus fixed-seed pseudo-random inputs;
#   - fuzz_<name>: built with Clang libFuzzer + ASan/UBSan when
#     -DFOREST_BUILD_FUZZERS=ON.

option(FOREST_BUILD_FUZZERS "Build Clang libFuzzer targets" OFF)

add_library(forest_fuzz_replay STATIC replay.c)
target_include_directories(forest_fuzz_replay PUBLIC ${CMAKE_SOURCE_DIR})
set_target_properties(forest_fuzz_replay PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)

if(FOREST_BUILD_FUZZERS)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "FOREST_BUILD_FUZZERS requires Clang++ (libFuzzer)")
    endif()
    set(FOREST_FUZZ_COMPILE_OPTIONS -fsanitize=fuzzer-no-link,address,undefined -fno-sanitize-recover=undefined)
    set(FOREST_FUZZ_LINK_OPTIONS -fsanitize=fuzzer,address,undefined)
endif()

function(forest_add_fuzz_target name random_count)
    cmake_parse_arguments(ARG "" "" "SOURCES;LIBS" ${ARGN})

    add_executable(fuzz_replay_${name} fuzz_${name}.cpp ${ARG_SOURCES})
    target_include_directories(fuzz_replay_${name} PRIVATE ${CMAKE_SOURCE_DIR})
    target_link_libraries(fuzz_replay_${name} PRIVATE forest_fuzz_replay ${ARG_LIBS})
    add_test(NAME fuzz.${name}
        COMMAND fuzz_replay_${name} ${CMAKE_CURRENT_SOURCE_DIR}/corpus/${name} --random ${random_count})
    set_tests_properties(fuzz.${name} PROPERTIES TIMEOUT 60)

    if(FOREST_BUILD_FUZZERS)
        add_executable(fuzz_${name} fuzz_${name}.cpp ${ARG_SOURCES})
        target_include_directories(fuzz_${name} PRIVATE ${CMAKE_SOURCE_DIR})
        target_link_libraries(fuzz_${name} PRIVATE ${ARG_LIBS})
        target_compile_options(fuzz_${name} PRIVATE ${FOREST_FUZZ_COMPILE_OPTIONS})
        target_link_options(fuzz_${name} PRIVATE ${FOREST_FUZZ_LINK_OPTIONS})
    endif()
endfunction()

forest_add_fuzz_target(notifications 5000
    SOURCES
        ${CMAKE_SOURCE_DIR}/services/services-app/notifications/notifyhelpers.cpp
    LIBS
        Qt6::Core Qt6::Gui Qt6::DBus
)

forest_add_fuzz_target(theme 5000
    LIBS
        ForestTheme::ForestTheme Qt6::Core Qt6::Gui
)

forest_add_fuzz_target(hotkey_dbus 5000
    LIBS
        hotkeyconfig Qt6::Core
)

forest_add_fuzz_target(codecs 5000
    LIBS
        mounts volume_shared clipboard_shared Qt6::Core
)

forest_add_fuzz_target(xcursor 5000
    SOURCES
        ${CMAKE_SOURCE_DIR}/system/system-settings/xcursorparse.cpp
    LIBS
        Qt6::Core
)

forest_add_fuzz_target(menusearch 5000
    SOURCES
        ${CMAKE_SOURCE_DIR}/panel/panel-plugins/mainmenu/calculator.cpp
        ${CMAKE_SOURCE_DIR}/panel/panel-plugins/mainmenu/searchmatch.cpp
    LIBS
        Qt6::Core
)

forest_add_fuzz_target(recentfiles 5000
    SOURCES
        ${CMAKE_SOURCE_DIR}/panel/panel-plugins/taskbar/recentfiles.cpp
        ${CMAKE_SOURCE_DIR}/library/appindex/execcommand.cpp
    LIBS
        Qt6::Core Qt6Xdg
)
target_include_directories(fuzz_replay_recentfiles PRIVATE ${CMAKE_SOURCE_DIR}/library/appindex)
if(FOREST_BUILD_FUZZERS)
    target_include_directories(fuzz_recentfiles PRIVATE ${CMAKE_SOURCE_DIR}/library/appindex)
endif()
