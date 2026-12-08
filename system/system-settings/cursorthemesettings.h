// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CURSORTHEMESETTINGS_H
#define CURSORTHEMESETTINGS_H

#include <QHash>
#include <QList>
#include <QObject>
#include <QPixmap>
#include <QStringList>

#include "listwidget.h"
#include "wideicondelegate.h"
#include "../../library/pluginutills/settings_plugin_interface.h"

class NominalSizeSpinBox;

class CursorThemeSettings : public QObject
{
    Q_OBJECT
public:
    CursorThemeSettings();

public slots:
    settings_page* get_settings_item(){ return settings_item; }
    void set_cursor_theme(QListWidgetItem *item);

signals:

private slots:
    void load_cursor_themes();
    QPixmap get_cursor_preview(QString theme, QString cursor, int size = 32);
    QPixmap combine_pixmaps(QList<QPixmap> pixmaps);
    void set_cursor_size();

private:
    void apply_sizes_for_theme(const QString &theme, int requested_size);

    settings_page *settings_item = nullptr;
    ListWidget *cursor_theme_list = nullptr;
    NominalSizeSpinBox *size_input = nullptr;
    QStringList theme_search_dirs;
    QHash<QString, QList<int>> theme_nominal_sizes;
};

#endif // CURSORTHEMESETTINGS_H
