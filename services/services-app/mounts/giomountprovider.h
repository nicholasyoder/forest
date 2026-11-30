// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GIOMOUNTPROVIDER_H
#define GIOMOUNTPROVIDER_H

#include "mountprovider.h"

#include <QSet>
#include <QTimer>

#include <memory>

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

private:
    struct Impl;
    std::unique_ptr<Impl> d;

    void scheduleRefresh();
    void rebuild();
    void setBusy(const QString &id, bool busy);
    void finishOp(const QString &id, const QString &op, bool ok, const QString &error);

    QSet<QString> m_busyIds;
    QTimer m_refreshTimer;
};

#endif // GIOMOUNTPROVIDER_H
