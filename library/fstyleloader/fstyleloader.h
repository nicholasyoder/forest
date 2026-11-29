// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FSTYLELOADER_H
#define FSTYLELOADER_H

#include <QString>
#include <QSettings>
#include <QApplication>
#include <QPalette>
#include <QStyle>
#include <forest-theme/foresttheme.h>
#include "forestoutlinestyle.h"

class fstyleloader{
public:
    // Sets the app palette, then stylesheet, from the current theme.
    // Palette first: QStyleSheetStyle snapshots widget palettes when it polishes.
    static void apply(const QString &classname){
        static bool style_set = false;
        if (!style_set) {
            qApp->setStyle(new ForestOutlineStyle); // resets the palette, so before applypalette
            style_set = true;
        }
        applypalette();
        // shared.css is styling common to Forest and Biome (e.g. QMenu).
        qApp->setStyleSheet(foresttheme::stylesheet(themesdir(), themechain(), {classname, "shared"}));
    }

    // QSS doesn't reach the app palette, which Qt resolves SVG currentColor
    // (Papirus panel icons) from; unstyled widgets draw from it too.
    static void applypalette(){
        bool found = false;
        const QPalette base = QApplication::style()->standardPalette();
        QPalette pal = foresttheme::palette(themesdir(), themechain(), base, &found);
        if (!found)
            pal = base;
        foresttheme::applyAccent(pal, accentoverride());
        qApp->setPalette(pal);
    }

private:
    static QString themesdir(){ return foresttheme::defaultDir(); }

    static QStringList themechain(){
        QSettings settings("Forest", "Forest");
        return foresttheme::chain(themesdir(), settings.value("theme", foresttheme::defaultTheme()).toString());
    }

    static QColor accentoverride(){
        QSettings settings("Forest", "Forest");
        return QColor(settings.value("accent_color").toString());
    }
};

#endif // FSTYLELOADER_H
