# Pure-logic unit tests, deterministic fuzz targets, and repository invariant checks.

add_executable(forest_theme_test forest_theme_test.cpp)
target_include_directories(forest_theme_test PRIVATE ${CMAKE_SOURCE_DIR})
target_compile_definitions(forest_theme_test PRIVATE TEST_THEMES_DIR="${CMAKE_SOURCE_DIR}/usr/share/forest/themes")
target_link_libraries(forest_theme_test PRIVATE ForestTheme::ForestTheme Qt6::Core Qt6::Gui)
add_test(NAME unit.forest_theme COMMAND forest_theme_test)

add_executable(icon_theme_pair_test
    icon_theme_pair_test.cpp
    ${CMAKE_SOURCE_DIR}/system/system-settings/iconthemepair.cpp
)
target_include_directories(icon_theme_pair_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(icon_theme_pair_test PRIVATE Qt6::Core)
add_test(NAME unit.icon_theme_pair COMMAND icon_theme_pair_test)

add_executable(notifications_test
    notifications_test.cpp
    ${CMAKE_SOURCE_DIR}/services/services-app/notifications/notifyhelpers.cpp
)
target_include_directories(notifications_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(notifications_test PRIVATE Qt6::Core Qt6::Gui Qt6::DBus)
add_test(NAME unit.notifications COMMAND notifications_test)

add_executable(outputs_test outputs_test.cpp)
target_include_directories(outputs_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(outputs_test PRIVATE outputs Qt6::Core)
add_test(NAME unit.outputs COMMAND outputs_test)

add_executable(hotkeyconfig_test hotkeyconfig_test.cpp)
target_include_directories(hotkeyconfig_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(hotkeyconfig_test PRIVATE hotkeyconfig forestbus PkgConfig::XKBCOMMON Qt6::Core Qt6::Gui)
add_test(NAME unit.hotkeyconfig COMMAND hotkeyconfig_test)

# These own bus names, so they need a private session bus.
find_program(DBUS_RUN_SESSION dbus-run-session)
if(DBUS_RUN_SESSION)
    set(PRIVATE_BUS ${DBUS_RUN_SESSION} --config-file=${CMAKE_CURRENT_SOURCE_DIR}/private-session.conf --)

    add_executable(compositorkeys_test compositorkeys_test.cpp)
    target_include_directories(compositorkeys_test PRIVATE ${CMAKE_SOURCE_DIR})
    target_link_libraries(compositorkeys_test PRIVATE hotkeyconfig Qt6::Core Qt6::DBus)
    add_test(NAME unit.compositorkeys COMMAND ${PRIVATE_BUS} $<TARGET_FILE:compositorkeys_test>)

    set(SYSTRAY_DIR ${CMAKE_SOURCE_DIR}/panel/panel-plugins/systray)
    set(WATCHER_DIR ${CMAKE_SOURCE_DIR}/services/services-app/systemtray)
    add_executable(systray_test
        systray_test.cpp
        dbus_fakes.h
        ${SYSTRAY_DIR}/systray.cpp
        ${SYSTRAY_DIR}/systray.h
        ${SYSTRAY_DIR}/trayicon.cpp
        ${SYSTRAY_DIR}/trayicon.h
        ${WATCHER_DIR}/statusnotifierwatcher.cpp
        ${WATCHER_DIR}/statusnotifierwatcher.h
    )
    target_include_directories(systray_test PRIVATE ${CMAKE_SOURCE_DIR} ${SYSTRAY_DIR})
    target_compile_definitions(systray_test PRIVATE TEST_THEMES_DIR="${CMAKE_SOURCE_DIR}/usr/share/forest/themes")
    target_link_libraries(systray_test PRIVATE panel-library ForestTheme::ForestTheme dbusmenu-lxqt Qt6::Widgets Qt6::DBus)
    add_test(NAME unit.systray COMMAND ${PRIVATE_BUS} $<TARGET_FILE:systray_test>)
    set_tests_properties(unit.systray PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    set(BATTERY_DIR ${CMAKE_SOURCE_DIR}/panel/panel-plugins/batterymonitor)
    add_executable(upower_test
        upower_test.cpp
        dbus_fakes.h
        ${BATTERY_DIR}/upowerbackend.cpp
        ${BATTERY_DIR}/upowerbackend.h
    )
    target_include_directories(upower_test PRIVATE ${CMAKE_SOURCE_DIR} ${BATTERY_DIR})
    target_link_libraries(upower_test PRIVATE Qt6::Core Qt6::DBus)
    add_test(NAME unit.upower COMMAND ${PRIVATE_BUS} $<TARGET_FILE:upower_test>)
    set_tests_properties(unit.upower PROPERTIES TIMEOUT 60)
endif()

add_executable(appindex_test appindex_test.cpp)
target_include_directories(appindex_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(appindex_test PRIVATE appindex Qt6::Core)
add_test(NAME unit.appindex COMMAND appindex_test)

find_package(Qt6 REQUIRED COMPONENTS Test) # QAbstractItemModelTester
set(MAINMENU_DIR ${CMAKE_SOURCE_DIR}/panel/panel-plugins/mainmenu)
add_executable(mainmenu_test
    mainmenu_test.cpp
    ${MAINMENU_DIR}/calculator.cpp
    ${MAINMENU_DIR}/menulist.cpp
    ${MAINMENU_DIR}/menulist.h
    ${MAINMENU_DIR}/menumodel.cpp
    ${MAINMENU_DIR}/menumodel.h
    ${MAINMENU_DIR}/menusearch.cpp
    ${MAINMENU_DIR}/searchmatch.cpp
)
target_include_directories(mainmenu_test PRIVATE ${CMAKE_SOURCE_DIR})
target_compile_definitions(mainmenu_test PRIVATE
    TEST_MAINMENU_APPLET_PATH="$<TARGET_FILE:mainmenu>"
    TEST_THEMES_DIR="${CMAKE_SOURCE_DIR}/usr/share/forest/themes"
)
target_link_libraries(mainmenu_test PRIVATE appindex toplevels pluginutills fstyleloader panel-library Qt6::Widgets Qt6::Test)
add_dependencies(mainmenu_test mainmenu)
add_test(NAME unit.mainmenu COMMAND mainmenu_test)
set_tests_properties(unit.mainmenu PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

add_executable(taskbar_test taskbar_test.cpp)
target_include_directories(taskbar_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(taskbar_test PRIVATE taskbar-model Qt6::Core)
add_test(NAME unit.taskbar COMMAND taskbar_test)
set_tests_properties(unit.taskbar PROPERTIES TIMEOUT 60)

add_executable(taskbar_launcher_test taskbar_launcher_test.cpp)
target_include_directories(taskbar_launcher_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(taskbar_launcher_test PRIVATE taskbar-model Qt6::Core Qt6::DBus)
add_test(NAME unit.taskbar_launcher COMMAND taskbar_launcher_test)
set_tests_properties(unit.taskbar_launcher PROPERTIES TIMEOUT 60)

add_executable(taskbar_recent_test taskbar_recent_test.cpp)
target_include_directories(taskbar_recent_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(taskbar_recent_test PRIVATE taskbar-model Qt6::Core)
add_test(NAME unit.taskbar_recent COMMAND taskbar_recent_test)
set_tests_properties(unit.taskbar_recent PROPERTIES TIMEOUT 60)

add_executable(taskbar_applet_test taskbar_applet_test.cpp)
target_include_directories(taskbar_applet_test PRIVATE ${CMAKE_SOURCE_DIR})
target_compile_definitions(taskbar_applet_test PRIVATE
    TEST_TASKBAR_APPLET_PATH="$<TARGET_FILE:taskbar>"
    TEST_THEMES_DIR="${CMAKE_SOURCE_DIR}/usr/share/forest/themes"
)
target_link_libraries(taskbar_applet_test PRIVATE taskbar-widgets pluginutills fstyleloader Qt6::GuiPrivate Qt6::Widgets
    Qt6::Test)
add_dependencies(taskbar_applet_test taskbar)
add_test(NAME unit.taskbar_applet COMMAND taskbar_applet_test)
set_tests_properties(unit.taskbar_applet PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# Loads the page into the real settings window, from a directory standing in for <libdir>/forest.
set(TASKBAR_SETTINGS_LIB_DIR ${CMAKE_CURRENT_BINARY_DIR}/taskbar-settings-lib)
add_executable(taskbar_settings_test
    taskbar_settings_test.cpp
    ${CMAKE_SOURCE_DIR}/settings/settingsmanager.cpp
    ${CMAKE_SOURCE_DIR}/settings/settingsmanager.h
)
target_include_directories(taskbar_settings_test PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/settings)
target_compile_definitions(taskbar_settings_test PRIVATE TEST_THEMES_DIR="${CMAKE_SOURCE_DIR}/usr/share/forest/themes")
target_compile_options(taskbar_settings_test PRIVATE
    -UFOREST_LIB_DIR "-DFOREST_LIB_DIR=\"${TASKBAR_SETTINGS_LIB_DIR}\"")
target_link_libraries(taskbar_settings_test PRIVATE pluginutills fstyleloader activation settings-widgets forestbus
    panelconfig Qt6::Widgets Qt6::DBus)
add_dependencies(taskbar_settings_test taskbar-settings)
add_custom_command(TARGET taskbar_settings_test POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${TASKBAR_SETTINGS_LIB_DIR}/settings
    COMMAND ${CMAKE_COMMAND} -E create_symlink
        $<TARGET_FILE:taskbar-settings> ${TASKBAR_SETTINGS_LIB_DIR}/settings/libtaskbar-settings.so)
add_test(NAME unit.taskbar_settings COMMAND taskbar_settings_test)
set_tests_properties(unit.taskbar_settings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# The same, with the panel's page scanning a stand-in applet directory too.
set(PANEL_SETTINGS_LIB_DIR ${CMAKE_CURRENT_BINARY_DIR}/panel-settings-lib)
add_library(panel-settings-under-test MODULE
    ${CMAKE_SOURCE_DIR}/panel/panel-settings/panelsettings.cpp
    ${CMAKE_SOURCE_DIR}/panel/panel-settings/panelsettings.h
)
target_link_libraries(panel-settings-under-test PRIVATE Qt6::Widgets pluginutills settings-widgets panel-library forestbus)
add_executable(panel_settings_test
    panel_settings_test.cpp
    ${CMAKE_SOURCE_DIR}/settings/settingsmanager.cpp
    ${CMAKE_SOURCE_DIR}/settings/settingsmanager.h
)
target_include_directories(panel_settings_test PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/settings)
target_compile_definitions(panel_settings_test PRIVATE TEST_THEMES_DIR="${CMAKE_SOURCE_DIR}/usr/share/forest/themes")
foreach(target panel-settings-under-test panel_settings_test)
    target_compile_options(${target} PRIVATE -UFOREST_LIB_DIR "-DFOREST_LIB_DIR=\"${PANEL_SETTINGS_LIB_DIR}\"")
endforeach()
target_link_libraries(panel_settings_test PRIVATE pluginutills fstyleloader activation settings-widgets forestbus
    panelconfig Qt6::Widgets Qt6::DBus)
add_dependencies(panel_settings_test panel-settings-under-test clock clock-settings sensors sensors-settings
    taskbar taskbar-settings quicklaunch)
add_custom_command(TARGET panel_settings_test POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${PANEL_SETTINGS_LIB_DIR}/settings ${PANEL_SETTINGS_LIB_DIR}/panel
    COMMAND ${CMAKE_COMMAND} -E create_symlink
        $<TARGET_FILE:panel-settings-under-test> ${PANEL_SETTINGS_LIB_DIR}/settings/libpanel-settings.so
    COMMAND ${CMAKE_COMMAND} -E create_symlink
        $<TARGET_FILE:quicklaunch> ${PANEL_SETTINGS_LIB_DIR}/panel/libquicklaunch.so)
foreach(applet clock sensors taskbar)
    add_custom_command(TARGET panel_settings_test POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E create_symlink
            $<TARGET_FILE:${applet}> ${PANEL_SETTINGS_LIB_DIR}/panel/lib${applet}.so
        COMMAND ${CMAKE_COMMAND} -E create_symlink
            $<TARGET_FILE:${applet}-settings> ${PANEL_SETTINGS_LIB_DIR}/settings/lib${applet}-settings.so)
endforeach()
add_test(NAME unit.panel_settings COMMAND panel_settings_test)
set_tests_properties(unit.panel_settings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# Every settings module, as listed by forest_add_settings_plugin().
set(SETTINGS_PAGES_LIB_DIR ${CMAKE_CURRENT_BINARY_DIR}/settings-pages-lib)
get_property(SETTINGS_PLUGINS GLOBAL PROPERTY FOREST_SETTINGS_PLUGINS)
add_executable(settings_pages_test
    settings_pages_test.cpp
    dbus_fakes.h
    ${CMAKE_SOURCE_DIR}/settings/settingsmanager.cpp
    ${CMAKE_SOURCE_DIR}/settings/settingsmanager.h
)
target_include_directories(settings_pages_test PRIVATE ${CMAKE_SOURCE_DIR} ${CMAKE_SOURCE_DIR}/settings)
target_compile_options(settings_pages_test PRIVATE
    -UFOREST_LIB_DIR "-DFOREST_LIB_DIR=\"${SETTINGS_PAGES_LIB_DIR}\"")
target_link_libraries(settings_pages_test PRIVATE pluginutills fstyleloader activation settings-widgets forestbus
    panelconfig Qt6::Widgets Qt6::DBus)
add_custom_command(TARGET settings_pages_test POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${SETTINGS_PAGES_LIB_DIR}/settings)
foreach(plugin ${SETTINGS_PLUGINS})
    add_dependencies(settings_pages_test ${plugin})
    add_custom_command(TARGET settings_pages_test POST_BUILD COMMAND ${CMAKE_COMMAND} -E create_symlink
        $<TARGET_FILE:${plugin}> ${SETTINGS_PAGES_LIB_DIR}/settings/lib${plugin}.so)
endforeach()
add_test(NAME unit.settings_pages COMMAND settings_pages_test)
set_tests_properties(unit.settings_pages PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

# The panel itself, loading real applets.
set(PANEL_LIB_DIR ${CMAKE_CURRENT_BINARY_DIR}/panel-lib)
set(PANEL_APP_DIR ${CMAKE_SOURCE_DIR}/panel/panel-app)
add_executable(panel_test
    panel_test.cpp
    ${PANEL_APP_DIR}/autohidemanager.cpp
    ${PANEL_APP_DIR}/autohidemanager.h
    ${PANEL_APP_DIR}/geometrymanager.cpp
    ${PANEL_APP_DIR}/geometrymanager.h
    ${PANEL_APP_DIR}/panel.cpp
    ${PANEL_APP_DIR}/panel.h
    ${PANEL_APP_DIR}/panelhost.cpp
    ${PANEL_APP_DIR}/panelhost.h
    ${PANEL_APP_DIR}/paneltooltip.cpp
    ${PANEL_APP_DIR}/paneltooltip.h
)
target_include_directories(panel_test PRIVATE ${CMAKE_SOURCE_DIR} ${PANEL_APP_DIR}
    ${CMAKE_SOURCE_DIR}/panel/panel-plugins/quicklaunch)
target_compile_definitions(panel_test PRIVATE TEST_THEMES_DIR="${CMAKE_SOURCE_DIR}/usr/share/forest/themes")
target_compile_options(panel_test PRIVATE -UFOREST_LIB_DIR "-DFOREST_LIB_DIR=\"${PANEL_LIB_DIR}\"")
target_link_libraries(panel_test PRIVATE ForestTheme::ForestTheme Qt6::Widgets Qt6::DBus forestbus panel-library screentracker toplevels
    appindex LayerShellQt::Interface activation pluginutills)
add_custom_command(TARGET panel_test POST_BUILD COMMAND ${CMAKE_COMMAND} -E make_directory ${PANEL_LIB_DIR}/panel)
foreach(applet clock cpumonitor deskswitch quicklaunch sensors systray taskbar)
    add_dependencies(panel_test ${applet})
    add_custom_command(TARGET panel_test POST_BUILD COMMAND ${CMAKE_COMMAND} -E create_symlink
        $<TARGET_FILE:${applet}> ${PANEL_LIB_DIR}/panel/lib${applet}.so)
endforeach()
add_dependencies(panel_test forestplatformtheme)
add_custom_command(TARGET panel_test POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${PANEL_LIB_DIR}/platformthemes
    COMMAND ${CMAKE_COMMAND} -E create_symlink
        $<TARGET_FILE:forestplatformtheme> ${PANEL_LIB_DIR}/platformthemes/libforestplatformtheme.so)
add_test(NAME unit.panel COMMAND panel_test)
set_tests_properties(unit.panel PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

add_executable(record_lists_test record_lists_test.cpp)
target_include_directories(record_lists_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(record_lists_test PRIVATE panelconfig hotkeyconfig sessionconfig Qt6::Core)
add_test(NAME unit.record_lists COMMAND record_lists_test)

add_executable(settings_upgrade_test
    settings_upgrade_test.cpp
)
target_include_directories(settings_upgrade_test PRIVATE
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/panel/panel-library
    ${CMAKE_SOURCE_DIR}/panel/panel-plugins/taskbar
)
target_compile_definitions(settings_upgrade_test PRIVATE FOREST_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(settings_upgrade_test PRIVATE settingsupgrade appindex hotkeyconfig forestbus sessionconfig Qt6::Core)
add_test(NAME unit.settings_upgrade COMMAND settings_upgrade_test)

add_executable(panel_anchor_test panel_anchor_test.cpp)
target_include_directories(panel_anchor_test PRIVATE ${CMAKE_SOURCE_DIR})
target_compile_definitions(panel_anchor_test PRIVATE
    TEST_CLOCK_APPLET_PATH="$<TARGET_FILE:clock>"
    TEST_THEMES_DIR="${CMAKE_SOURCE_DIR}/usr/share/forest/themes"
    TEST_QUICKLAUNCH_APPLET_PATH="$<TARGET_FILE:quicklaunch>"
    TEST_PANEL_SETTINGS_PATH="$<TARGET_FILE:panel-settings>"
)
target_link_libraries(panel_anchor_test PRIVATE panel-library ForestTheme::ForestTheme Qt6::Core Qt6::Gui Qt6::Widgets)
add_dependencies(panel_anchor_test clock quicklaunch panel-settings)
add_test(NAME unit.panel_anchor COMMAND panel_anchor_test)
set_tests_properties(unit.panel_anchor PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(fileops_test fileops_test.cpp)
target_include_directories(fileops_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(fileops_test PRIVATE fileops Qt6::Core)
add_test(NAME unit.fileops COMMAND fileops_test)

add_executable(codecs_test codecs_test.cpp)
target_include_directories(codecs_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(codecs_test PRIVATE mounts volume_shared clipboard_shared Qt6::Core)
add_test(NAME unit.codecs COMMAND codecs_test)

add_executable(wallpaper_test wallpaper_test.cpp)
target_include_directories(wallpaper_test PRIVATE ${CMAKE_SOURCE_DIR})
target_compile_definitions(wallpaper_test PRIVATE FOREST_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(wallpaper_test PRIVATE wallpaper Qt6::Gui)
add_test(NAME unit.wallpaper COMMAND wallpaper_test)

add_executable(crashrecovery_test
    crashrecovery_test.cpp
    ${CMAKE_SOURCE_DIR}/services/services-app/crashrecovery/crashincident.cpp
)
target_include_directories(crashrecovery_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(crashrecovery_test PRIVATE Qt6::Core)
add_test(NAME unit.crashrecovery COMMAND crashrecovery_test)

add_executable(cursor_env_test
    cursor_env_test.cpp
    ${CMAKE_SOURCE_DIR}/system/system-settings/xcursorparse.cpp
)
target_include_directories(cursor_env_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(cursor_env_test PRIVATE sessionenv Qt6::Core Qt6::DBus)
add_test(NAME unit.cursor_env COMMAND cursor_env_test)

add_executable(gpu_test gpu_test.cpp)
target_include_directories(gpu_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(gpu_test PRIVATE gpumetrics Qt6::Core)
add_test(NAME unit.gpu COMMAND gpu_test)

add_executable(settings_portal_test
    settings_portal_test.cpp
    ${CMAKE_SOURCE_DIR}/portal/settingsportal.cpp
    ${CMAKE_SOURCE_DIR}/portal/settingsportal.h
)
target_include_directories(settings_portal_test PRIVATE ${CMAKE_SOURCE_DIR})
target_link_libraries(settings_portal_test PRIVATE ForestTheme::ForestTheme Qt6::Core Qt6::Gui Qt6::DBus)
add_test(NAME unit.settings_portal COMMAND settings_portal_test)

set(BATTERY_POPUP_DIR ${CMAKE_SOURCE_DIR}/panel/panel-plugins/batterymonitor)
set(DEVICES_POPUP_DIR ${CMAKE_SOURCE_DIR}/panel/panel-plugins/devices)
set(VOLUME_POPUP_DIR ${CMAKE_SOURCE_DIR}/panel/panel-plugins/volume)
set(CLIPBOARD_POPUP_DIR ${CMAKE_SOURCE_DIR}/panel/panel-plugins/clipboard)
set(CPU_POPUP_DIR ${CMAKE_SOURCE_DIR}/panel/panel-plugins/cpumonitor)
set(MEM_POPUP_DIR ${CMAKE_SOURCE_DIR}/panel/panel-plugins/memorymonitor)
set(GPU_POPUP_DIR ${CMAKE_SOURCE_DIR}/panel/panel-plugins/gpumonitor)
set(VRAM_POPUP_DIR ${CMAKE_SOURCE_DIR}/panel/panel-plugins/vrammonitor)
set(SENSORS_POPUP_DIR ${CMAKE_SOURCE_DIR}/panel/panel-plugins/sensors)
add_executable(popup_scale_test
    popup_scale_test.cpp
    ${BATTERY_POPUP_DIR}/batterypopup.cpp
    ${BATTERY_POPUP_DIR}/batterypopup.h
    ${BATTERY_POPUP_DIR}/upowerbackend.cpp
    ${BATTERY_POPUP_DIR}/upowerbackend.h
    ${DEVICES_POPUP_DIR}/devicespopup.cpp
    ${DEVICES_POPUP_DIR}/devicespopup.h
    ${VOLUME_POPUP_DIR}/volumepopup.cpp
    ${VOLUME_POPUP_DIR}/volumepopup.h
    ${CLIPBOARD_POPUP_DIR}/clipboardpopup.cpp
    ${CLIPBOARD_POPUP_DIR}/clipboardpopup.h
    ${CPU_POPUP_DIR}/cpupopup.cpp
    ${CPU_POPUP_DIR}/cpupopup.h
    ${MEM_POPUP_DIR}/memorypopup.cpp
    ${MEM_POPUP_DIR}/memorypopup.h
    ${GPU_POPUP_DIR}/gpupopup.cpp
    ${GPU_POPUP_DIR}/gpupopup.h
    ${VRAM_POPUP_DIR}/vrampopup.cpp
    ${VRAM_POPUP_DIR}/vrampopup.h
    ${SENSORS_POPUP_DIR}/sensorspopup.cpp
    ${SENSORS_POPUP_DIR}/sensorspopup.h
    ${MAINMENU_DIR}/menulist.cpp
    ${MAINMENU_DIR}/menulist.h
    ${MAINMENU_DIR}/menumodel.cpp
    ${MAINMENU_DIR}/menumodel.h
)
target_include_directories(popup_scale_test PRIVATE
    ${CMAKE_SOURCE_DIR}
    ${BATTERY_POPUP_DIR}
    ${DEVICES_POPUP_DIR}
    ${VOLUME_POPUP_DIR}
    ${CLIPBOARD_POPUP_DIR}
    ${CPU_POPUP_DIR}
    ${MEM_POPUP_DIR}
    ${GPU_POPUP_DIR}
    ${VRAM_POPUP_DIR}
    ${SENSORS_POPUP_DIR}
    ${MAINMENU_DIR}
)
target_compile_definitions(popup_scale_test PRIVATE TEST_THEMES_DIR="${CMAKE_SOURCE_DIR}/usr/share/forest/themes")
target_link_libraries(popup_scale_test PRIVATE
    panel-library ForestTheme::ForestTheme fstyleloader mounts volume_shared clipboard_shared gpumetrics
    Qt6::Widgets Qt6::DBus
)
add_test(NAME unit.popup_scale COMMAND popup_scale_test)
set_tests_properties(unit.popup_scale PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

add_executable(ui_size_test
    ui_size_test.cpp
    ${CMAKE_SOURCE_DIR}/system/system-settings/forestthemesettings.cpp
    ${CMAKE_SOURCE_DIR}/system/system-settings/forestthemesettings.h
    ${CMAKE_SOURCE_DIR}/system/system-settings/iconthemepair.cpp
    ${CMAKE_SOURCE_DIR}/system/system-settings/iconthemepair.h
)
target_include_directories(ui_size_test PRIVATE
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/system/system-settings
)
target_compile_definitions(ui_size_test PRIVATE TEST_THEMES_DIR="${CMAKE_SOURCE_DIR}/usr/share/forest/themes")
target_link_libraries(ui_size_test PRIVATE
    settings-widgets profiles fstyleloader forestbus ForestTheme::ForestTheme Qt6::Widgets Qt6::DBus
)
add_test(NAME unit.ui_size COMMAND ui_size_test)
set_tests_properties(unit.ui_size PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

add_executable(desktop_profiles_test
    desktop_profiles_test.cpp
    ${CMAKE_SOURCE_DIR}/system/system-settings/desktopprofilessettings.cpp
    ${CMAKE_SOURCE_DIR}/system/system-settings/desktopprofilessettings.h
)
target_include_directories(desktop_profiles_test PRIVATE
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/desktop
    ${CMAKE_SOURCE_DIR}/panel/panel-library
    ${CMAKE_SOURCE_DIR}/panel/panel-plugins/taskbar
    ${CMAKE_SOURCE_DIR}/panel/panel-plugins/quicklaunch
    ${CMAKE_SOURCE_DIR}/system/system-settings
)
target_compile_definitions(desktop_profiles_test PRIVATE
    TEST_THEMES_DIR="${CMAKE_SOURCE_DIR}/usr/share/forest/themes"
    TEST_PROFILES_DIR="${CMAKE_SOURCE_DIR}/usr/share/forest/profiles"
    FOREST_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)
target_link_libraries(desktop_profiles_test PRIVATE
    profiles settings-widgets fstyleloader forestbus ForestTheme::ForestTheme Qt6::Widgets Qt6::DBus
)
add_test(NAME unit.desktop_profiles COMMAND desktop_profiles_test)
set_tests_properties(unit.desktop_profiles PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

add_subdirectory(fuzz)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME check.themes_qss
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/checks/check_themes_qss.py ${CMAKE_SOURCE_DIR})
    add_test(NAME check.dbus_applets
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/checks/check_dbus_applets.py ${CMAKE_SOURCE_DIR})
    add_test(NAME check.docs_versions
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/checks/check_docs_versions.py ${CMAKE_SOURCE_DIR})
    add_test(NAME unit.forest_report
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_forest_report.py ${CMAKE_SOURCE_DIR})
else()
    message(WARNING "Python3 not found; skipping invariant checks and forest-report tests")
endif()
