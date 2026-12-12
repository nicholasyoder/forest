// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef AUTOSTARTSETTINGS_H
#define AUTOSTARTSETTINGS_H

#include <QList>
#include <QObject>
#include <QStringList>
#include <QWidget>

#include "settings_plugin_interface.h"

class QLineEdit;
class QVBoxLayout;
class SettingsBinder;

class AutostartListWidget : public QWidget {
    Q_OBJECT
public:
    explicit AutostartListWidget(QWidget *parent = nullptr);

    void setCommands(const QStringList &commands);
    QStringList commands() const;
    void addEmptyRow();

signals:
    void changedImmediate();
    void changedDebounced();

private:
    void appendRow(const QString &command, bool focus);

    QVBoxLayout *m_layout = nullptr;
    QList<QLineEdit *> m_edits;
};

class AutostartSettings : public QObject {
    Q_OBJECT
public:
    AutostartSettings();
    settings_page *get_settings_item() { return settings_item; }

private:
    settings_page *settings_item = nullptr;
    SettingsBinder *binder = nullptr;
    AutostartListWidget *list_widget = nullptr;
};

#endif // AUTOSTARTSETTINGS_H
