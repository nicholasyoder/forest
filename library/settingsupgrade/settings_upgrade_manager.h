// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SETTINGSUPGRADEMANAGER_H
#define SETTINGSUPGRADEMANAGER_H

#include <QObject>
#include <QSettings>
#include <QString>

class SettingsUpgradeManager : public QObject {
    Q_OBJECT
public:
    explicit SettingsUpgradeManager(QObject *parent = nullptr,
                                    const QString &defaultsDir = QStringLiteral("/etc/forest"),
                                    const QString &configDir = QString());
    void perform_upgrades();
    // Upgrades an existing config directory (e.g. a temporary copy of a profile) up to targetVersion.
    void upgrade_to_version(const QString &targetVersion);

private:
    QString config_file(const QString &name) const;
    QString instance_file(const QString &id) const;
    bool has_config(const QString &name) const;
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

    QSettings *settings = nullptr;
    QString defaults_dir_path;
    QString config_dir_path;
    bool is_live = true;
};

#endif // SETTINGSUPGRADEMANAGER_H
