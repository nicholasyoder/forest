// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SYSTEMSETTINGS_H
#define SYSTEMSETTINGS_H

#include "settings_plugin_interface.h"

#include "aboutpage.h"
#include "hardwarepage.h"
#include "desktopprofilessettings.h"
#include "forestthemesettings.h"
#include "fontsettings.h"
#include "iconthemesettings.h"
#include "cursorthemesettings.h"
#include "displays/displayspage.h"
#include "displays/nightlightpage.h"
#include "mounts/mountspage.h"
#include "loginsettings.h"

class SystemSettings : public QObject, settings_plugin_interface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_SETTINGS_PLUGIN_IID FILE "systemsettings.json")
    Q_INTERFACES(settings_plugin_interface)
public:
    SystemSettings();
    ~SystemSettings();

    QList<settings_page*> pages() override;

private:
    AboutPage *about_page = nullptr;
    HardwarePage *hardware_page = nullptr;
    MountsPage *mounts_page = nullptr;
    CursorThemeSettings *cursor_theme_settings = nullptr;
    DesktopProfilesSettings *desktop_profiles_settings = nullptr;
    ForestThemeSettings *forest_theme_settings = nullptr;
    FontSettings *font_settings = nullptr;
    IconThemeSettings *icon_theme_settings = nullptr;
    DisplaysPage *displays_page = nullptr;
    NightLightPage *night_light_page = nullptr;
    LoginSettings *login_settings = nullptr;
};

#endif // SYSTEMSETTINGS_H
