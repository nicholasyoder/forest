// SPDX-License-Identifier: LGPL-3.0-or-later

#include "autostartsettings.h"
#include "sessionconfig.h"
#include "settingsbinder.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

AutostartListWidget::AutostartListWidget(QWidget *parent) : QWidget(parent) {
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(6);
}

void AutostartListWidget::setCommands(const QStringList &commands) {
    m_edits.clear();
    while (QLayoutItem *item = m_layout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    for (const QString &cmd : commands)
        appendRow(cmd, false);
}

QStringList AutostartListWidget::commands() const {
    QStringList out;
    out.reserve(m_edits.size());
    for (const QLineEdit *edit : m_edits)
        out.append(edit->text());
    return out;
}

void AutostartListWidget::addEmptyRow() {
    appendRow(QString(), true);
    emit changedImmediate();
}

void AutostartListWidget::appendRow(const QString &command, bool focus) {
    auto *row = new QWidget(this);
    auto *h_layout = new QHBoxLayout(row);
    h_layout->setContentsMargins(0, 0, 0, 0);

    auto *cmd_edit = new QLineEdit(command, row);
    cmd_edit->setPlaceholderText(tr("Command"));
    h_layout->addWidget(cmd_edit);

    auto *remove_bt = new QPushButton(QIcon::fromTheme("edit-delete"), QString(), row);
    remove_bt->setToolTip(tr("Remove"));
    h_layout->addWidget(remove_bt);

    m_edits.append(cmd_edit);
    m_layout->addWidget(row);

    connect(cmd_edit, &QLineEdit::textEdited, this, &AutostartListWidget::changedDebounced);
    connect(remove_bt, &QPushButton::clicked, this, [this, row, cmd_edit] {
        m_edits.removeOne(cmd_edit);
        m_layout->removeWidget(row);
        row->deleteLater();
        emit changedImmediate();
    });

    if (focus)
        cmd_edit->setFocus();
}

AutostartSettings::AutostartSettings() {
    settings_item = new settings_page("session/autostart", "Autostart", "preferences-system-session");
    settings_item->set_keywords({"startup", "login", "xdg", "session", "applications", "apps", "programs", "launch"});

    binder = new SettingsBinder("Forest", "Session", QString(), this);
    connect(settings_item, &settings_category::opened, binder, &SettingsBinder::load);

    auto *general_group = new settings_widget_group;
    settings_item->add_child(general_group);
    auto *xdg_checkbox = new QCheckBox;
    binder->bind(xdg_checkbox, sessionconfig::kLaunchXdgAutostart, sessionconfig::kLaunchXdgAutostartDefault);
    general_group->add_child(new settings_widget("Launch XDG autostart apps", "", xdg_checkbox));

    auto *autostart_group = new settings_widget_group("Commands");
    settings_item->add_child(autostart_group);

    list_widget = new AutostartListWidget;
    auto write_commands = [this](QSettings &settings) {
        sessionconfig::writeAutostartCommands(settings, list_widget->commands());
    };
    binder->bind_custom(list_widget, &AutostartListWidget::changedImmediate,
        [this](QSettings &settings) {
            list_widget->setCommands(sessionconfig::readAutostartCommands(settings));
        },
        write_commands);
    connect(list_widget, &AutostartListWidget::changedDebounced, this, [this, write_commands] {
        binder->changed(list_widget, write_commands, false);
    });
    autostart_group->add_child(new settings_widget("", "", list_widget));

    auto *add_bt = new QPushButton(QIcon::fromTheme("list-add"), "");
    add_bt->setToolTip("Add");
    connect(add_bt, &QPushButton::clicked, list_widget, &AutostartListWidget::addEmptyRow);
    autostart_group->add_child(new settings_widget("Add command", "", add_bt));

    binder->load();
}
