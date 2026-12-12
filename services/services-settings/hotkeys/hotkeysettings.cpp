// SPDX-License-Identifier: LGPL-3.0-or-later

#include "hotkeysettings.h"
#include "edithotkeywidget.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QTimer>

#include "forestbus.h"
#include "hotkeyconfig.h"

HotkeySettings::HotkeySettings() {
    settings_item = new settings_page("input/hotkeys", "Hotkeys", "preferences-desktop-keyboard");
    settings_item->set_keywords({"keyboard", "shortcuts", "keybindings", "global"});
    connect(settings_item, &settings_category::opened, this, &HotkeySettings::refresh);
}

void HotkeySettings::load_hotkeys() {
    hotkey_widget_group = new settings_widget_group;
    settings_item->add_child(hotkey_widget_group);

    const QStringList unbound = unbound_ids();
    QSettings settings("Forest", "Forest");
    for (const HotkeyEntry &entry : hotkeyconfig::readHotkeys(settings)) {
        QWidget *item_widget = new QWidget;
        QHBoxLayout *h_layout = new QHBoxLayout(item_widget);
        h_layout->setContentsMargins(QMargins(0, 0, 0, 0));
        h_layout->addSpacing(5);
        if (unbound.contains(entry.id)) {
            QLabel *warning_label = new QLabel;
            warning_label->setPixmap(QIcon::fromTheme("dialog-warning").pixmap(16, 16));
            warning_label->setToolTip("Not bound: the compositor refused this shortcut or another one already uses it.");
            h_layout->addWidget(warning_label);
        }
        QLabel *keys_label = new QLabel(hotkeyconfig::triggerDisplay(entry.trigger));
        keys_label->setStyleSheet("color: grey;");
        h_layout->addWidget(keys_label);
        h_layout->addSpacing(5);

        const QString id = entry.id;
        QPushButton *edit_bt = new QPushButton(QIcon::fromTheme("edit"), "");
        connect(edit_bt, &QPushButton::clicked, this, [this, id] { edit_item(id); });
        edit_bt->setToolTip("Edit");
        h_layout->addWidget(edit_bt);

        QPushButton *remove_bt = new QPushButton(QIcon::fromTheme("edit-delete"), "");
        connect(remove_bt, &QPushButton::clicked, this, [this, id] { remove_item(id); });
        remove_bt->setToolTip("Remove");
        h_layout->addWidget(remove_bt);

        hotkey_widget_group->add_child(new settings_widget(entry.description, "", item_widget));
    }

    QPushButton *add_bt = new QPushButton(QIcon::fromTheme("edit-add"), "");
    add_bt->setToolTip("Add");
    connect(add_bt, &QPushButton::clicked, this, &HotkeySettings::add_item);
    hotkey_widget_group->add_child(new settings_widget("Add hotkey", "", add_bt));
}

// Ids the shell couldn't bind a trigger for; empty if it isn't running.
QStringList HotkeySettings::unbound_ids() const {
    QDBusMessage call = forestbus::methodCall(forestbus::hotkeys, QStringLiteral("unboundHotkeys"));
    const QDBusMessage reply = QDBusConnection::sessionBus().call(call, QDBus::Block, 500);
    return reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()
        ? reply.arguments().first().toStringList() : QStringList();
}

void HotkeySettings::refresh() {
    settings_item->clear();
    load_hotkeys();
    settings_item->notify_updated();
}

void HotkeySettings::reload_hotkeys() {
    refresh();
    forestbus::callAsync(forestbus::hotkeys, QStringLiteral("reloadhotkeys"));
    // The rebind is async; show what it left unbound once it's done.
    QTimer::singleShot(1500, this, &HotkeySettings::refresh);
}

void HotkeySettings::add_item() {
    edit_item(QString());
}

void HotkeySettings::edit_item(const QString &entry_id) {
    auto *dialog = new edithotkeywidget;
    connect(dialog, &QDialog::finished, dialog, &QObject::deleteLater);

    HotkeyData data;
    data.repeatInterval = hotkeyconfig::kDefaultRepeatIntervalMs;
    if (!entry_id.isEmpty()) {
        QSettings settings("Forest", "Forest");
        for (const HotkeyEntry &entry : hotkeyconfig::readHotkeys(settings)) {
            if (entry.id != entry_id)
                continue;
            data.trigger = entry.trigger;
            data.description = entry.description;
            data.action = entry.action;
            data.repeat = entry.repeat;
            data.repeatInterval = entry.repeatInterval;
            data.allowOnLockscreen = entry.allowOnLockscreen;
            break;
        }
    }

    connect(dialog, &edithotkeywidget::data_updated, this, [this, entry_id](const HotkeyData &updated) {
        QSettings settings("Forest", "Forest");
        QList<HotkeyEntry> entries = hotkeyconfig::readHotkeys(settings);

        HotkeyEntry record;
        record.description = updated.description;
        record.trigger = updated.trigger;
        record.action = updated.action;
        record.repeat = updated.repeat;
        record.repeatInterval = updated.repeatInterval;
        record.allowOnLockscreen = updated.allowOnLockscreen;

        bool replaced = false;
        if (!entry_id.isEmpty()) {
            for (HotkeyEntry &existing : entries) {
                if (existing.id == entry_id) {
                    record.id = existing.id;
                    existing = record;
                    replaced = true;
                    break;
                }
            }
        }
        if (!replaced)
            entries.append(record);

        hotkeyconfig::writeHotkeys(settings, entries);
        settings.sync();
        reload_hotkeys();
    });

    dialog->set_data(data);
    dialog->show();
}

void HotkeySettings::remove_item(const QString &entry_id) {
    QSettings settings("Forest", "Forest");
    QList<HotkeyEntry> entries = hotkeyconfig::readHotkeys(settings);
    entries.removeIf([&entry_id](const HotkeyEntry &entry) { return entry.id == entry_id; });
    hotkeyconfig::writeHotkeys(settings, entries);
    settings.sync();
    reload_hotkeys();
}
