// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SETTINGSUPGRADEMANAGER_H
#define SETTINGSUPGRADEMANAGER_H

#include <QObject>
#include <QSettings>

class SettingsUpgradeManager : public QObject {
    Q_OBJECT
public:
    explicit SettingsUpgradeManager(QObject *parent = nullptr,
                                    const QString &defaultsDir = QStringLiteral("/etc/forest"));
    void perform_upgrades();
private:
    QSettings *settings = nullptr;
    QString defaults_dir_path;
    void load_defaults();

    void upgrade_0_7_9();
    void upgrade_0_9_0();
    void upgrade_0_10_0();
    void upgrade_0_10_1();
    void upgrade_0_11_1();
    void upgrade_0_12_0();
    void upgrade_0_13_0();
    void upgrade_0_16_0();
    void upgrade_0_17_0();
};

#endif // SETTINGSUPGRADEMANAGER_H
