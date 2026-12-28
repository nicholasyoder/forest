// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FSTYLELOADER_H
#define FSTYLELOADER_H

#include <QString>
#include <QSettings>
#include <QApplication>
#include <QEvent>
#include <QObject>
#include <QPalette>
#include <QStyle>
#include <QTimer>
#include <cmath>
#include <forest-theme/foresttheme.h>
#include "forestoutlinestyle.h"

class fstyleloader{
public:
    // Sets the app palette, then stylesheet, from the current theme.
    // Palette first: QStyleSheetStyle snapshots widget palettes when it polishes.
    static void apply(const QString &classname){
        if (!qApp->property("_forest_outline_style_set").toBool()) {
            qApp->setStyle(new ForestOutlineStyle); // resets the palette, so before applypalette
            qApp->setProperty("_forest_outline_style_set", true);
        }
        qApp->setProperty("_forest_style_classname", classname);
        installFontWatcher();
        applypalette();
        QSettings settings("Forest", "Forest");
        const foresttheme::UiScale scale = foresttheme::readUiScale(settings);
        // Set before setStyleSheet() so StyleChange listeners see the new scale.
        qApp->setProperty("_forest_ui_scale", scale.uiScale());
        qApp->setProperty("_forest_ui_text_scale", scale.textScale());
        // shared.css is styling common to Forest and Biome (e.g. QMenu).
        qApp->setStyleSheet(foresttheme::stylesheet(
            themesdir(), themechain(), {classname, "shared"},
            scale.uiScale(), scale.textScale()));
        // Notifies in-process listeners (e.g. per-panel stylesheets) to rebuild.
        qApp->setProperty("_forest_style_revision", qApp->property("_forest_style_revision").toInt() + 1);
    }

    static qreal uiScale(){
        if (!qApp)
            return 1.0;
        bool ok = false;
        const qreal v = qApp->property("_forest_ui_scale").toReal(&ok);
        return (ok && std::isfinite(v) && v > 0.0) ? v : 1.0;
    }

    static qreal textScale(){
        if (!qApp)
            return 1.0;
        bool ok = false;
        const qreal v = qApp->property("_forest_ui_text_scale").toReal(&ok);
        return (ok && std::isfinite(v) && v > 0.0) ? v : uiScale();
    }

    static int scalePx(int basePx){
        return foresttheme::scalePx(basePx, uiScale());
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
    // App-level QStyleSheetStyle doesn't re-propagate fonts to WA_StyleSheet children on ApplicationFontChange.
    static void installFontWatcher(){
        if (!qApp || qApp->findChild<QObject *>(QStringLiteral("_forestStyleFontWatcher"), Qt::FindDirectChildrenOnly))
            return;
        class FontWatcher : public QObject {
        public:
            explicit FontWatcher(QObject *parent) : QObject(parent) {
                setObjectName(QStringLiteral("_forestStyleFontWatcher"));
            }
            bool eventFilter(QObject *, QEvent *event) override {
                if (event->type() == QEvent::ApplicationFontChange && !pending) {
                    pending = true;
                    QTimer::singleShot(0, this, [this]() {
                        pending = false;
                        const QString cls = qApp->property("_forest_style_classname").toString();
                        if (!cls.isEmpty())
                            fstyleloader::apply(cls);
                    });
                }
                return false;
            }
        private:
            bool pending = false;
        };
        qApp->installEventFilter(new FontWatcher(qApp));
    }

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
