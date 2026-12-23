// SPDX-License-Identifier: LGPL-3.0-or-later

#include "edithotkeywidget.h"
#include "ui_edithotkeywidget.h"

#include "displayprofiles.h"
#include "hotkeyconfig.h"

#include <QMessageBox>

namespace {
constexpr int kActionRole = Qt::UserRole;
constexpr int kDescriptionRole = Qt::UserRole + 1;
}

edithotkeywidget::edithotkeywidget(QWidget *parent) : QDialog(parent), ui(new Ui::edithotkeywidget){
    ui->setupUi(this);
    setModal(true);
    ui->commandRbt->setChecked(true);
    connect(ui->repeatCbox, &QCheckBox::toggled, ui->repeatIntervalSbox, &QSpinBox::setEnabled);
    connect(ui->okbt, &QPushButton::clicked, this, &edithotkeywidget::accept_data);
    connect(ui->cancelbt, &QPushButton::clicked, this, &QDialog::reject);
    connect(ui->commandRbt, &QRadioButton::toggled, this, [this](bool on){ if (on) ui->stackedWidget->setCurrentIndex(0); });
    connect(ui->customdbusRbt, &QRadioButton::toggled, this, [this](bool on){ if (on) ui->stackedWidget->setCurrentIndex(1); });
    connect(ui->builtindbusRbt, &QRadioButton::toggled, this, [this](bool on){ if (on) ui->stackedWidget->setCurrentIndex(2); });
    connect(ui->builtindbusLwidget, &QListWidget::currentItemChanged, this, &edithotkeywidget::builtin_item_changed);
}

edithotkeywidget::~edithotkeywidget(){
    delete ui;
}

void edithotkeywidget::set_data(const HotkeyData& data){
    saved_trigger = data.trigger;
    ui->shortcutbt->set_trigger(data.trigger);
    ui->descriptionTbox->setText(data.description);
    ui->repeatCbox->setChecked(data.repeat);
    ui->repeatIntervalSbox->setEnabled(data.repeat);
    ui->repeatIntervalSbox->setValue(data.repeatInterval);
    ui->allowOnLockscreenCbox->setChecked(data.allowOnLockscreen);
    load_builtins();

    const auto dbusAction = hotkeyconfig::parseDBusAction(data.action);
    if (!dbusAction) {
        ui->commandRbt->setChecked(true);
        ui->commandTbox->setText(data.action);
    }
    else if (QListWidgetItem *builtin = find_builtin(data.action)) {
        ui->builtindbusRbt->setChecked(true);
        const QSignalBlocker blocker(ui->builtindbusLwidget); // keep the description as saved
        ui->builtindbusLwidget->setCurrentItem(builtin);
    }
    else {
        ui->customdbusRbt->setChecked(true);
        ui->serviceTbox->setText(dbusAction->service);
        ui->pathTbox->setText(dbusAction->path);
        ui->interfaceTbox->setText(dbusAction->interface);
        ui->methodTbox->setText(dbusAction->method);
        ui->argTbox->setText(dbusAction->arg);
        ui->busCbox->setCurrentIndex(dbusAction->systemBus ? 1 : 0);
    }
}

void edithotkeywidget::load_builtins(){
    const QSignalBlocker blocker(ui->builtindbusLwidget);
    ui->builtindbusLwidget->clear();
    auto add = [this](const QString &description, const DBusHotkeyAction &action, const QString &note = QString()){
        auto *item = new QListWidgetItem(description, ui->builtindbusLwidget);
        item->setData(kActionRole, hotkeyconfig::formatDBusAction(action));
        item->setData(kDescriptionRole, description);
        item->setToolTip(note);
    };

    for (const BuiltinHotkeyAction &builtin : hotkeyconfig::builtinActions())
        add(builtin.description, builtin.action, builtin.note);
    add("Next display profile", hotkeyconfig::nextDisplayProfileAction());
    DisplayProfiles profiles;
    profiles.load();
    for (const DisplayProfile &profile : DisplayProfiles::sortedByName(profiles.profiles()))
        add(hotkeyconfig::displayProfileDescription(profile.name), hotkeyconfig::displayProfileAction(profile.id));
}

// Compares parsed fields: older entries were written in QHash key order.
QListWidgetItem *edithotkeywidget::find_builtin(const QString &action) const{
    const auto parsed = hotkeyconfig::parseDBusAction(action);
    if (!parsed) return nullptr;
    for (int i = 0; i < ui->builtindbusLwidget->count(); i++){
        QListWidgetItem *item = ui->builtindbusLwidget->item(i);
        const auto candidate = hotkeyconfig::parseDBusAction(item->data(kActionRole).toString());
        if (candidate && candidate->sameTarget(*parsed))
            return item;
    }
    return nullptr;
}

// Follows the selection unless the user wrote their own description.
void edithotkeywidget::builtin_item_changed(QListWidgetItem *current, QListWidgetItem *previous){
    const QString description = ui->descriptionTbox->text();
    if (current && (description.isEmpty() || (previous && description == previous->data(kDescriptionRole).toString())))
        ui->descriptionTbox->setText(current->data(kDescriptionRole).toString());
}

void edithotkeywidget::accept_data(){
    const QString trigger = ui->shortcutbt->trigger();
    if (trigger.isEmpty()){
        QMessageBox::information(this, "Hotkey", "Click the shortcut button and press the keys to use.");
        return;
    }
    // Only for a new shortcut, so entries that already clash stay editable.
    if (trigger != saved_trigger && conflict_check){
        if (const QString conflict = conflict_check(trigger); !conflict.isEmpty()){
            QMessageBox::information(this, "Hotkey", conflict);
            return;
        }
    }
    HotkeyData data;
    data.trigger = trigger;
    data.description = ui->descriptionTbox->text();
    data.repeat = ui->repeatCbox->isChecked();
    data.repeatInterval = ui->repeatIntervalSbox->value();
    data.allowOnLockscreen = ui->allowOnLockscreenCbox->isChecked();

    if (ui->commandRbt->isChecked()){
        data.action = ui->commandTbox->text();
    }
    else if (ui->customdbusRbt->isChecked()){
        DBusHotkeyAction action;
        action.service = ui->serviceTbox->text();
        action.path = ui->pathTbox->text();
        action.interface = ui->interfaceTbox->text();
        action.method = ui->methodTbox->text();
        action.arg = ui->argTbox->text();
        action.systemBus = ui->busCbox->currentIndex() == 1;
        data.action = hotkeyconfig::formatDBusAction(action);
    }
    else if (QListWidgetItem *builtin = ui->builtindbusLwidget->currentItem()){
        data.action = builtin->data(kActionRole).toString();
    }
    else {
        return; // built-in type with nothing picked
    }

    emit data_updated(data);
    accept();
}
