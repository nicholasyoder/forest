// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FORESTTHEMESETTINGS_H
#define FORESTTHEMESETTINGS_H

#include <QColor>
#include <QList>
#include <QObject>

#include "colorbutton.h"
#include "listwidget.h"
#include "../../library/pluginutills/settings_plugin_interface.h"

class QAbstractButton;
class QPushButton;

class ForestThemeSettings : public QObject
{
    Q_OBJECT
public:
    ForestThemeSettings();

public slots:
    settings_page* get_settings_item(){ return settings_item; }

private slots:
    void load_desktop_themes();
    void set_desktop_theme(QListWidgetItem *theme_item);
    void set_accent_color(const QColor &color);

private:
    void apply_theme_and_accent();
    void sync_accent_ui();

    settings_page *settings_item = nullptr;
    ListWidget *forest_theme_list = nullptr;
    QList<QAbstractButton*> accent_swatches;
    ColorButton *accent_color_button = nullptr;
    QPushButton *reset_accent_button = nullptr;
};

#endif // FORESTTHEMESETTINGS_H
