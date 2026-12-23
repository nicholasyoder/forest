// SPDX-License-Identifier: LGPL-3.0-or-later

#include "hotkeysettings.h"
#include "edithotkeywidget.h"
#include "shortcutbutton.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>

#include "forestbus.h"
#include "hotkeyconfig.h"

HotkeySettings::HotkeySettings() {
    settings_item = new settings_page("input/hotkeys");
    connect(settings_item, &settings_category::opened, this, &HotkeySettings::refresh);

    rebind_timer.setSingleShot(true);
    rebind_timer.setInterval(500);
    connect(&rebind_timer, &QTimer::timeout, this, [this] {
        forestbus::callAsync(forestbus::hotkeys, QStringLiteral("reloadhotkeys"));
        refresh_timer.start();
    });
    refresh_timer.setSingleShot(true);
    refresh_timer.setInterval(1500);
    connect(&refresh_timer, &QTimer::timeout, this, [this] {
        if (ShortcutButton::capturing())
            refresh_timer.start(); // a refresh would cancel it
        else
            refresh();
    });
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

void HotkeySettings::load_compositor_keys() {
    compositor_keys = compositorkeys::load();
    if (!compositor_keys)
        return;

    auto *group = new settings_widget_group("Windows and workspaces");
    settings_item->add_child(group);

    for (const compositorkeys::Action &action : std::as_const(compositor_keys->actions)) {
        QWidget *item_widget = new QWidget;
        QHBoxLayout *h_layout = new QHBoxLayout(item_widget);
        h_layout->setContentsMargins(QMargins(0, 0, 0, 0));

        auto *shortcut_bt = new ShortcutButton;
        shortcut_bt->setMinimumWidth(180);
        shortcut_bt->set_empty_text("Not set");
        shortcut_bt->set_meta_tap_allowed(false);
        shortcut_bt->set_trigger(action.trigger);
        connect(shortcut_bt, &ShortcutButton::captured, this, [this, action, shortcut_bt](const QString &trigger) {
            const QString conflict = trigger_conflict(trigger, QString(), action.id);
            if (conflict.isEmpty()) {
                set_compositor_trigger(action, trigger);
                return;
            }
            shortcut_bt->set_trigger(action.trigger);
            QMessageBox::information(shortcut_bt->window(), "Hotkey", conflict);
        }, Qt::QueuedConnection);
        h_layout->addWidget(shortcut_bt);

        QPushButton *clear_bt = new QPushButton(QIcon::fromTheme("edit-delete"), "");
        clear_bt->setToolTip("Turn off");
        clear_bt->setEnabled(!action.trigger.isEmpty());
        connect(clear_bt, &QPushButton::clicked, this, [this, action] { set_compositor_trigger(action, QString()); });
        h_layout->addWidget(clear_bt);

        QPushButton *reset_bt = new QPushButton(QIcon::fromTheme("edit-undo"), "");
        reset_bt->setToolTip(action.defaultTrigger.isEmpty()
            ? QStringLiteral("Reset to default (not set)")
            : QStringLiteral("Reset to default (%1)").arg(hotkeyconfig::triggerDisplay(action.defaultTrigger)));
        reset_bt->setEnabled(action.customized());
        connect(reset_bt, &QPushButton::clicked, this, [this, action, reset_bt] {
            const QString conflict = trigger_conflict(action.defaultTrigger, QString(), action.id);
            if (conflict.isEmpty())
                set_compositor_trigger(action, action.defaultTrigger);
            else
                QMessageBox::information(reset_bt->window(), "Hotkey", conflict);
        });
        h_layout->addWidget(reset_bt);

        group->add_child(new settings_widget(action.description, "", item_widget));
    }

    for (const compositorkeys::Reserved &reserved : std::as_const(compositor_keys->reserved)) {
        QLabel *keys_label = new QLabel(hotkeyconfig::triggerDisplay(reserved.trigger));
        keys_label->setStyleSheet("color: grey;");
        keys_label->setToolTip("This shortcut can't be changed.");
        group->add_child(new settings_widget(reserved.description, "", keys_label));
    }
}

void HotkeySettings::set_compositor_trigger(const compositorkeys::Action &action, const QString &trigger) {
    if (!compositor_keys || !compositorkeys::setTrigger(*compositor_keys, action, trigger))
        QMessageBox::warning(nullptr, "Hotkey", "Couldn't save the shortcut.");
    refresh();
    // Forest's hotkeys may want a key this freed, or have lost one it took.
    rebind_timer.start();
}

QString HotkeySettings::trigger_conflict(const QString &trigger, const QString &hotkey_id,
                                         const QString &action_id) const {
    const auto in_use = [&trigger](const QString &by) {
        return QStringLiteral("%1 is already used by \"%2\". Change that one first.")
            .arg(hotkeyconfig::triggerDisplay(trigger), by);
    };
    QSettings settings("Forest", "Forest");
    for (const HotkeyEntry &entry : hotkeyconfig::readHotkeys(settings)) {
        if (entry.id != hotkey_id && hotkeyconfig::sameTrigger(entry.trigger, trigger))
            return in_use(entry.description);
    }
    if (!compositor_keys)
        return QString();
    for (const compositorkeys::Action &action : compositor_keys->actions) {
        if (action.id != action_id && hotkeyconfig::sameTrigger(action.trigger, trigger))
            return in_use(action.description);
    }
    for (const compositorkeys::Reserved &reserved : compositor_keys->reserved) {
        if (hotkeyconfig::sameTrigger(reserved.trigger, trigger))
            return QStringLiteral("%1 is reserved for \"%2\".")
                .arg(hotkeyconfig::triggerDisplay(trigger), reserved.description);
    }
    return QString();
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
    load_compositor_keys();
    settings_item->notify_updated();
}

void HotkeySettings::reload_hotkeys() {
    refresh();
    forestbus::callAsync(forestbus::hotkeys, QStringLiteral("reloadhotkeys"));
    refresh_timer.start();
}

void HotkeySettings::add_item() {
    edit_item(QString());
}

void HotkeySettings::edit_item(const QString &entry_id) {
    auto *dialog = new edithotkeywidget;
    connect(dialog, &QDialog::finished, dialog, &QObject::deleteLater);

    dialog->set_conflict_check([this, entry_id](const QString &trigger) {
        return trigger_conflict(trigger, entry_id, QString());
    });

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
