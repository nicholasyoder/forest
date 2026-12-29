// SPDX-License-Identifier: LGPL-3.0-or-later

#include "systemsettings.h"

SystemSettings::SystemSettings(){
}

QList<settings_page*> SystemSettings::pages(){
    about_page = new AboutPage;
    hardware_page = new HardwarePage;
    mounts_page = new MountsPage;
    displays_page = new DisplaysPage;
    night_light_page = new NightLightPage;
    desktop_profiles_settings = new DesktopProfilesSettings;
    forest_theme_settings = new ForestThemeSettings;
    font_settings = new FontSettings;
    icon_theme_settings = new IconThemeSettings;
    cursor_theme_settings = new CursorThemeSettings;
    login_settings = new LoginSettings;

    return {about_page->get_settings_item(), hardware_page->get_settings_item(),
            mounts_page->get_settings_item(),
            displays_page->get_settings_item(), night_light_page->get_settings_item(),
            desktop_profiles_settings->get_settings_item(),
            forest_theme_settings->get_settings_item(), font_settings->get_settings_item(),
            icon_theme_settings->get_settings_item(),
            cursor_theme_settings->get_settings_item(), login_settings->get_settings_item()};
}

SystemSettings::~SystemSettings(){
    delete about_page;
    delete hardware_page;
    delete mounts_page;
    delete desktop_profiles_settings;
    delete forest_theme_settings;
    delete font_settings;
    delete icon_theme_settings;
    delete cursor_theme_settings;
    delete login_settings;
    delete displays_page;
    delete night_light_page;
}


