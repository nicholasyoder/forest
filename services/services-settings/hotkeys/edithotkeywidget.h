// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef EDITHOTKEYWIDGET_H
#define EDITHOTKEYWIDGET_H

#include <QDialog>
#include <QListWidgetItem>

#include <functional>

class HotkeyData{
public:
    QString trigger; // spec-grammar, see hotkeyconfig::kTriggerKey
    QString description;
    QString action; // Forest.conf form: a command or a DBUS: action
    bool repeat = false;
    int repeatInterval = 0; // ms
    bool allowOnLockscreen = false;
};

namespace Ui { class edithotkeywidget; }
class edithotkeywidget : public QDialog{
    Q_OBJECT
public:
    explicit edithotkeywidget(QWidget *parent = nullptr);
    ~edithotkeywidget();
    void set_data(const HotkeyData& data);
    // Returns why a newly recorded trigger can't be used, or an empty string.
    void set_conflict_check(std::function<QString(const QString &trigger)> check) { conflict_check = std::move(check); }
signals:
    void data_updated(const HotkeyData& data);
private slots:
    void accept_data();
    void builtin_item_changed(QListWidgetItem *current, QListWidgetItem *previous);
private:
    Ui::edithotkeywidget *ui;
    QString saved_trigger;
    std::function<QString(const QString &)> conflict_check;
    void load_builtins();
    QListWidgetItem *find_builtin(const QString &action) const;
};

#endif // EDITHOTKEYWIDGET_H
