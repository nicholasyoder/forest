// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef HOTKEYSETTINGS_H
#define HOTKEYSETTINGS_H

#include <QObject>
#include <QString>
#include <QStringList>

#include "settings_plugin_interface.h"

class HotkeySettings : public QObject {
    Q_OBJECT
public:
    HotkeySettings();

public slots:
    settings_page *get_settings_item() { return settings_item; }

private slots:
    void load_hotkeys();
    // Rebuilds the page from Forest.conf (it may have changed while closed).
    void refresh();
    void reload_hotkeys();
    void add_item();

private:
    void edit_item(const QString &entry_id);
    void remove_item(const QString &entry_id);
    QStringList unbound_ids() const;

    settings_page *settings_item = nullptr;
    settings_widget_group *hotkey_widget_group = nullptr;
};

#endif // HOTKEYSETTINGS_H
