// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FORESTTHEMESETTINGS_H
#define FORESTTHEMESETTINGS_H

#include <QColor>
#include <QList>
#include <QObject>
#include <QString>

#include "colorbutton.h"
#include "listwidget.h"
#include "../../library/pluginutills/settings_plugin_interface.h"

class QAbstractButton;
class QCheckBox;
class QLabel;
class QPushButton;

class ThemeUndoBar;

class ForestThemeSettings : public QObject
{
    Q_OBJECT
public:
    ForestThemeSettings();

public slots:
    settings_page *get_settings_item() { return settings_item; }

private slots:
    void load_desktop_themes();
    void set_desktop_theme(QListWidgetItem *theme_item);
    void set_accent_color(const QColor &color);
    void set_match_icon_theme(bool enabled);
    void undo_last_change();

private:
    struct UndoSnapshot {
        bool valid = false;
        QString theme;
        bool hasAccent = false;
        QColor accent;
        bool hasIconTheme = false;
        QString iconTheme;
    };

    UndoSnapshot capture_snapshot() const;
    QString theme_display_name(const QString &theme_id) const;
    void apply_theme_and_accent();
    void sync_theme_list();
    void sync_accent_ui();
    void sync_icon_pairing_ui();

    settings_page *settings_item = nullptr;
    ListWidget *forest_theme_list = nullptr;
    QCheckBox *match_icon_checkbox = nullptr;
    QLabel *icon_pair_hint_label = nullptr;

    QList<QAbstractButton *> accent_swatches;
    ColorButton *accent_color_button = nullptr;
    QPushButton *reset_accent_button = nullptr;

    ThemeUndoBar *undo_bar = nullptr;
    UndoSnapshot undo_snapshot;
};

#endif // FORESTTHEMESETTINGS_H
