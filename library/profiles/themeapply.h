// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <QColor>
#include <QSettings>
#include <QString>

#include <forest-theme/foresttheme.h>
#include "forestbus.h"
#include "fstyleloader.h"
#include "toolkitsync.h"

// Live-apply helpers shared by the Theme settings page and Desktop Profiles.
namespace themeapply {

struct Options {
    bool syncThemeAndAccent = true;
    bool syncUiSize = true;
    bool syncIconTheme = false;
    bool syncFonts = false;
    bool reloadWallpaper = false;
    bool reloadShellStylesheet = true;
    bool applySelf = true;
};

inline void applyAppearance(const Options &opts = {})
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    settings.sync();

    const QString theme = settings.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
    const QColor accent(settings.value(QStringLiteral("accent_color")).toString());

    if (opts.syncThemeAndAccent || opts.syncUiSize) {
        // Biome watches its config and restyles/rescales decorations, menus, and switcher live.
        QSettings biome(QStringLiteral("Biome"), QStringLiteral("Biome"));
        if (opts.syncThemeAndAccent) {
            biome.setValue(QStringLiteral("Theme/name"), theme);
            if (accent.isValid())
                biome.setValue(QStringLiteral("Theme/accent"), accent.name(QColor::HexRgb));
            else
                biome.remove(QStringLiteral("Theme/accent"));
        }
        if (opts.syncUiSize) {
            const std::optional<int> storedText = foresttheme::readUiSizePercent(
                settings, QLatin1String(foresttheme::kUiTextSizeKey));
            const foresttheme::UiScale scale = foresttheme::readUiScale(settings);
            if (scale.uiPercent == foresttheme::kDefaultUiSize)
                biome.remove(QStringLiteral("Theme/scale"));
            else
                biome.setValue(QStringLiteral("Theme/scale"), scale.uiScale());
            if (!storedText)
                biome.remove(QStringLiteral("Theme/text_scale"));
            else
                biome.setValue(QStringLiteral("Theme/text_scale"), scale.textScale());
        }
        biome.sync();
    }

    if (opts.syncThemeAndAccent)
        toolkitsync::applyTheme(theme, accent);
    if (opts.syncIconTheme)
        toolkitsync::applyIconTheme(
            settings.value(QStringLiteral("icon_theme"), foresttheme::defaultIconTheme()).toString());
    if (opts.syncFonts)
        toolkitsync::applyFonts(foresttheme::readSystemFont(settings), foresttheme::readFixedFont(settings));

    if (opts.reloadShellStylesheet)
        forestbus::callAsync(forestbus::shell, QStringLiteral("loadstylesheet"));
    if (opts.applySelf)
        fstyleloader::apply(QStringLiteral("settings"));
    if (opts.reloadWallpaper)
        forestbus::callAsync(forestbus::desktop, QStringLiteral("reloadwallpaper"));
}

inline void applyThemeAndAccent(bool applySelf = true)
{
    Options opts;
    opts.syncThemeAndAccent = true;
    opts.syncUiSize = false;
    opts.applySelf = applySelf;
    applyAppearance(opts);
}

inline void applyUiSize(bool applySelf = true)
{
    Options opts;
    opts.syncThemeAndAccent = false;
    opts.syncUiSize = true;
    opts.applySelf = applySelf;
    applyAppearance(opts);
}

} // namespace themeapply
