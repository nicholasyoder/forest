// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <QDBusArgument>
#include <QDBusContext>
#include <QDBusVariant>
#include <QFileSystemWatcher>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

#include <forest-theme/foresttheme.h>

struct PortalAccentColor {
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;

    bool operator==(const PortalAccentColor &other) const {
        return r == other.r && g == other.g && b == other.b;
    }
    bool operator!=(const PortalAccentColor &other) const {
        return !(*this == other);
    }
};

using PortalSettingsMap = QMap<QString, QVariantMap>;

Q_DECLARE_METATYPE(PortalAccentColor)
Q_DECLARE_METATYPE(PortalSettingsMap)

QDBusArgument &operator<<(QDBusArgument &arg, const PortalAccentColor &color);
const QDBusArgument &operator>>(const QDBusArgument &arg, PortalAccentColor &color);

class SettingsPortal : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Settings")
    Q_PROPERTY(uint version READ version CONSTANT)

public:
    static constexpr const char *kBusName = "org.freedesktop.impl.portal.desktop.forest";
    static constexpr const char *kObjectPath = "/org/freedesktop/portal/desktop";
    static constexpr const char *kAppearanceNamespace = "org.freedesktop.appearance";

    explicit SettingsPortal(QString configFilePath = defaultConfigFilePath(),
                            QString themeDir = foresttheme::defaultDir(),
                            QObject *parent = nullptr);

    static void registerMetaTypes();
    static QString defaultConfigFilePath();
    static bool namespaceMatches(const QString &ns, const QStringList &patterns);

    uint version() const { return 1; }
    void reload();

public slots:
    Q_SCRIPTABLE PortalSettingsMap ReadAll(const QStringList &namespaces) const;
    Q_SCRIPTABLE QDBusVariant Read(const QString &ns, const QString &key) const;

signals:
    Q_SCRIPTABLE void SettingChanged(const QString &ns, const QString &key, const QDBusVariant &value);

private:
    struct AppearanceState {
        quint32 colorScheme = 0;
        bool hasAccent = false;
        PortalAccentColor accent;
        quint32 contrast = 0;
    };

    AppearanceState loadState() const;
    void watchConfigPaths();

    QString m_configFilePath;
    QString m_themeDir;
    AppearanceState m_state;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_debounce = nullptr;
};
