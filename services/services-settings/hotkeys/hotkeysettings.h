// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef HOTKEYSETTINGS_H
#define HOTKEYSETTINGS_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <optional>

#include "compositorkeys.h"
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
    // The compositor's own hotkeys; adds nothing if it doesn't describe any.
    void load_compositor_keys();
    void set_compositor_trigger(const compositorkeys::Action &action, const QString &trigger);
    // Why `trigger` can't be used: what else has it, skipping the entry being
    // edited (a Forest hotkey or compositor action ID). Empty if it's free.
    QString trigger_conflict(const QString &trigger, const QString &hotkey_id, const QString &action_id) const;

    settings_page *settings_item = nullptr;
    settings_widget_group *hotkey_widget_group = nullptr;
    std::optional<compositorkeys::Keybindings> compositor_keys;
    QTimer rebind_timer;  // lets the compositor apply its config before Forest rebinds
    QTimer refresh_timer; // rebinding is async; shows what it left unbound
};

#endif // HOTKEYSETTINGS_H
