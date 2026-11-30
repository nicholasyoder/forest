// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GIOMOUNTPROVIDER_H
#define GIOMOUNTPROVIDER_H

#include "mountprovider.h"
#include "mountsconfig.h"

#include <QList>
#include <QSet>
#include <QTimer>

#include <functional>
#include <memory>

class QDBusMessage;

class GioMountProvider : public MountProvider {
    Q_OBJECT

public:
    explicit GioMountProvider(QObject *parent = nullptr);
    ~GioMountProvider() override;

    QString prefix() const override { return QStringLiteral("gio:"); }
    QList<mounts::MountItem> items() const override;
    void mount(const QString &id) override;
    void unmount(const QString &id) override;
    void eject(const QString &id) override;

    void setConfig(const QSet<QString> &remountUuids, const QList<mounts::SavedShare> &savedShares);
    void setMountPoint(const QString &id, const QString &mountPoint,
                       std::function<void(bool ok, const QString &error, bool cancelled)> callback);

private slots:
    void onUdisksInterfacesAdded(const QDBusMessage &msg);
    void onUdisksInterfacesRemoved(const QDBusMessage &msg);
    void onUdisksPropertiesChanged(const QDBusMessage &msg);

private:
    struct Impl;
    std::unique_ptr<Impl> d;

    void refreshUdisksBlocks();
    void scheduleRefresh();
    void rebuild();
    void setBusy(const QString &id, bool busy);
    void finishOp(const QString &id, const QString &op, bool ok, const QString &error);

    QSet<QString> m_busyIds;
    QSet<QString> m_remountUuids;
    QList<mounts::SavedShare> m_savedShares;
    QTimer m_refreshTimer;
};

#endif // GIOMOUNTPROVIDER_H
