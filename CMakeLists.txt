cmake_minimum_required(VERSION 3.18)
project(forest VERSION 0.15.0 LANGUAGES CXX C)

# Default to /usr: plugin paths are baked in at compile time, so /usr/local would be wrong.
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
    set(CMAKE_INSTALL_PREFIX /usr CACHE PATH "Install prefix" FORCE)
endif()
include(GNUInstallDirs)
# Absolute plugin dir (/usr/lib64/forest on Fedora); staging installs relocate files, not this.
set(FOREST_LIB_DIR "${CMAKE_INSTALL_FULL_LIBDIR}/forest")
add_compile_definitions(FOREST_LIB_DIR="${FOREST_LIB_DIR}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# Match distro full-RELRO / immediate binding in local builds too.
include(CheckLinkerFlag)
check_linker_flag(CXX "LINKER:-z,relro,-z,now" FOREST_LINKER_FULL_RELRO)
if(FOREST_LINKER_FULL_RELRO)
    add_link_options("LINKER:-z,relro,-z,now")
endif()

# Plugins are dlopen'd; an undefined symbol only fails at load (silently skipped) on distros that link with -z now.
# Clang leaves the sanitizer runtime out of modules; the executable provides it.
if(NOT CMAKE_MODULE_LINKER_FLAGS MATCHES "-fsanitize")
    string(APPEND CMAKE_MODULE_LINKER_FLAGS " -Wl,--no-undefined")
endif()

# Custom cmake modules
list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)
include(ForestDeps)

# Find Qt6
find_package(Qt6 REQUIRED COMPONENTS Core Gui GuiPrivate Svg Widgets DBus Network WaylandClient WaylandClientPrivate)

# Find external dependencies
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND_PROTOCOLS REQUIRED wayland-protocols>=1.40)
pkg_get_variable(WAYLAND_PROTOCOLS_DATADIR wayland-protocols pkgdatadir)
pkg_check_modules(XCURSOR REQUIRED IMPORTED_TARGET xcursor)
pkg_check_modules(PULSEAUDIO REQUIRED IMPORTED_TARGET libpulse)
pkg_check_modules(POLKIT_QT6 REQUIRED IMPORTED_TARGET polkit-qt6-agent-1 polkit-qt6-core-1)
pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)
pkg_check_modules(UDEV REQUIRED IMPORTED_TARGET libudev)
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)

find_package(qt6xdg REQUIRED)
find_package(LayerShellQt REQUIRED)
find_package(dbusmenu-lxqt REQUIRED)

find_path(SENSORS_INCLUDE_DIR sensors/sensors.h)
find_library(SENSORS_LIBRARY NAMES sensors)

if(NOT SENSORS_INCLUDE_DIR OR NOT SENSORS_LIBRARY)
    message(FATAL_ERROR "libsensors not found (install lm_sensors-devel / libsensors-dev).")
endif()

# Not pkg-config: pam.pc drags in libaudit-dev via Requires.private.
find_path(PAM_INCLUDE_DIR security/pam_appl.h)
find_library(PAM_LIBRARY NAMES pam)

if(NOT PAM_INCLUDE_DIR OR NOT PAM_LIBRARY)
    message(FATAL_ERROR "libpam not found (install pam-devel / libpam0g-dev).")
endif()

# Build library subdirectories first (static libs)
add_subdirectory(library)

# Build applications and plugins
add_subdirectory(forest)
add_subdirectory(desktop)
add_subdirectory(panel)
add_subdirectory(services)
add_subdirectory(session)
add_subdirectory(settings)
add_subdirectory(logout)
add_subdirectory(system)
add_subdirectory(greeter)
add_subdirectory(locker)
add_subdirectory(screenshot)
add_subdirectory(sharepicker)
add_subdirectory(platformtheme)
add_subdirectory(portal)

option(FOREST_BUILD_TESTS "Build unit tests, replayable fuzzers, and invariant checks" ON)
if(FOREST_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# Install config and data files
install(PROGRAMS tools/forest-report DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY usr/share/wayland-sessions/ DESTINATION share/wayland-sessions)
install(DIRECTORY usr/share/applications/ DESTINATION share/applications)
install(DIRECTORY usr/share/forest/ DESTINATION share/forest USE_SOURCE_PERMISSIONS)
install(DIRECTORY usr/share/wallpapers/forest/ DESTINATION share/wallpapers/forest)
install(DIRECTORY usr/share/themes/ DESTINATION share/themes)
install(DIRECTORY usr/share/icons/ DESTINATION share/icons)
install(FILES usr/share/xdg-desktop-portal/forest-portals.conf DESTINATION share/xdg-desktop-portal)
configure_file(usr/share/polkit-1/actions/org.forest.login.policy.in
               ${CMAKE_BINARY_DIR}/org.forest.login.policy @ONLY)
install(FILES ${CMAKE_BINARY_DIR}/org.forest.login.policy DESTINATION share/polkit-1/actions)
install(DIRECTORY usr/lib/systemd/system/ DESTINATION lib/systemd/system COMPONENT greeter)
install(DIRECTORY usr/lib/systemd/user/ DESTINATION lib/systemd/user)
# Single source of truth for default theme/dir/icon theme: library/forest-theme/include/forest-theme/foresttheme.h.
file(READ "${CMAKE_SOURCE_DIR}/library/forest-theme/include/forest-theme/foresttheme.h" _foresttheme_h)
foreach(_pair
    "FOREST_THEME_DIR;defaultDir"
    "FOREST_DEFAULT_THEME;defaultTheme"
    "FOREST_DEFAULT_ICON_THEME;defaultIconTheme")
    list(GET _pair 0 _var)
    list(GET _pair 1 _fn)
    string(REGEX MATCH "${_fn}\\(\\)[^\\\"]*\"([^\"]+)\"" _match "${_foresttheme_h}")
    if(NOT CMAKE_MATCH_1)
        message(FATAL_ERROR "Failed to extract ${_fn}() from foresttheme.h")
    endif()
    set(${_var} "${CMAKE_MATCH_1}")
endforeach()

configure_file(etc/forest/Forest.conf.in ${CMAKE_BINARY_DIR}/Forest.conf @ONLY)
configure_file(etc/biome/conf.d/50-forest.conf.in ${CMAKE_BINARY_DIR}/50-forest.conf @ONLY)
# Last: non-root staging installs abort here, skipping any rule after.
install(DIRECTORY etc/forest/ DESTINATION /etc/forest PATTERN "greetd.toml" EXCLUDE PATTERN "*.in" EXCLUDE)
install(FILES ${CMAKE_BINARY_DIR}/Forest.conf DESTINATION /etc/forest)
install(FILES etc/forest/greetd.toml DESTINATION /etc/forest COMPONENT greeter)
install(FILES etc/pam.d/forest-locker DESTINATION /etc/pam.d)
install(FILES ${CMAKE_BINARY_DIR}/50-forest.conf DESTINATION /etc/biome/conf.d)
install(FILES etc/xdg/xdg-desktop-portal-wlr/Forest DESTINATION /etc/xdg/xdg-desktop-portal-wlr)
