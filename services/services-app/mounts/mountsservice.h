// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MOUNTSSERVICE_H
#define MOUNTSSERVICE_H

#include "mountitem.h"
#include "mountsconfig.h"

#include <QDBusContext>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

#include <memory>

class GioMountProvider;
class MountProvider;
class SshfsMountProvider;

class MountsService : public QObject, protected QDBusContext {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.mounts")

public:
    explicit MountsService(QObject *parent = nullptr);
    ~MountsService() override;

    void setup();

public slots:
    Q_SCRIPTABLE QString listItems() const;
    Q_SCRIPTABLE void mount(const QString &id);
    Q_SCRIPTABLE void unmount(const QString &id);
    Q_SCRIPTABLE void eject(const QString &id);
    Q_SCRIPTABLE void open(const QString &id, const QString &activationToken);

    Q_SCRIPTABLE QString getConfig() const;
    Q_SCRIPTABLE bool setDriveRemount(const QString &uuid, bool enabled, const QString &name, const QString &icon);
    Q_SCRIPTABLE QString setDriveMountPoint(const QString &id, const QString &mountPoint);
    Q_SCRIPTABLE QString saveShare(const QString &id, const QString &name, const QString &uri, bool mountAtLogin);
    Q_SCRIPTABLE bool removeShare(const QString &id);
    Q_SCRIPTABLE QString saveSshfsMount(const QString &id, const QString &name, const QString &host,
                                        int port, const QString &user, const QString &remotePath,
                                        const QString &mountPoint, bool mountAtLogin);
    Q_SCRIPTABLE bool removeSshfsMount(const QString &id);

signals:
    Q_SCRIPTABLE void itemsChanged();
    Q_SCRIPTABLE void configChanged();
    Q_SCRIPTABLE void operationFinished(const QString &id, const QString &op, bool ok, const QString &error);

private:
    struct NetWait;

    void addProvider(MountProvider *provider);
    MountProvider *providerFor(const QString &id) const;
    bool findItem(const QString &id, mounts::MountItem *out) const;
    void syncConfigToProviders();
    void refreshRememberedDriveMetadata();
    void runLoginRemounts();
    void runLoginShareMounts();
    void cancelNetworkWait();
    void launchItem(const mounts::MountItem &item, const QString &activationToken) const;
    void onOperationFinished(const QString &id, const QString &op, bool ok, const QString &error);
    static void sendNotification(const QString &summary, const QString &body, const QString &icon);

    mounts::MountsConfig m_config;
    GioMountProvider *m_gioProvider = nullptr;
    SshfsMountProvider *m_sshfsProvider = nullptr;
    QList<MountProvider *> m_providers;
    QHash<QString, QString> m_pendingOpen; // id -> activationToken
    QHash<QString, QString> m_opNames;     // id -> display name captured before eject/unmount
    QSet<QString> m_silentOps;             // login-initiated mounts (log errors, no notification)
    QTimer m_networkWaitTimeout;
    std::unique_ptr<NetWait> m_netWait;
};

#endif // MOUNTSSERVICE_H
