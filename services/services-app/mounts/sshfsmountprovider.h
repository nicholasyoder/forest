// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SSHFSMOUNTPROVIDER_H
#define SSHFSMOUNTPROVIDER_H

#include "mountprovider.h"
#include "mountsconfig.h"
#include "transferlock.h"

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <map>

class QProcess;
class QSocketNotifier;

class SshfsMountProvider : public MountProvider {
    Q_OBJECT

public:
    explicit SshfsMountProvider(QObject *parent = nullptr);
    ~SshfsMountProvider() override;

    QString prefix() const override { return QStringLiteral("sshfs:"); }
    QList<mounts::MountItem> items() const override;
    void mount(const QString &id) override;
    void unmount(const QString &id) override;
    void eject(const QString &id) override;

    void setConfig(const QList<mounts::SavedSshfs> &savedMounts);

    // Active fuse.sshfs mount paths from /proc/self/mountinfo (used to avoid GIO duplicates).
    static QSet<QString> readActiveSshfsMountPaths();

private:
    struct ActiveMount {
        QString mountPoint;
        QString mountSource;
        bool canUnmount = true;

        bool operator==(const ActiveMount &other) const {
            return mountPoint == other.mountPoint
                && mountSource == other.mountSource
                && canUnmount == other.canUnmount;
        }
    };

    struct Entry {
        mounts::MountItem item;
        mounts::SavedSshfs saved;
        bool hasSaved = false;
    };

    void onMountInfoActivated();
    bool refreshMountInfo(bool forceRebuild);
    void rebuild();
    void setBusy(const QString &id, bool busy);
    void finishOp(const QString &id, const QString &op, bool ok, const QString &error);

    int m_mountInfoFd = -1;
    QSocketNotifier *m_mountInfoNotifier = nullptr;
    QList<ActiveMount> m_activeMounts;
    QSet<QString> m_allMountPoints;
    QList<mounts::SavedSshfs> m_savedMounts;
    QHash<QString, Entry> m_entries;
    QStringList m_order;
    QSet<QString> m_busyIds;
    QHash<QString, QProcess *> m_runningProcs;
    std::map<QString, mounts::TransferLock> m_opLocks;
};

#endif // SSHFSMOUNTPROVIDER_H
