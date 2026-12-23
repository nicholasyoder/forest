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

#include <functional>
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
    void probeMounts();
    void setDead(const QString &mountPoint, bool dead);
    void setBusy(const QString &id, bool busy);
    void runStep(const QString &id, const QString &program, const QStringList &args,
                 std::function<void(bool ok, const QString &error)> done);
    void clearDeadMount(const QString &id, const mounts::SavedSshfs &saved);
    void startSshfs(const QString &id, const mounts::SavedSshfs &saved);
    void finishOp(const QString &id, const QString &op, bool ok, const QString &error);

    int m_mountInfoFd = -1;
    QSocketNotifier *m_mountInfoNotifier = nullptr;
    QList<ActiveMount> m_activeMounts;
    QSet<QString> m_allMountPoints;
    QSet<QString> m_deadMountPoints; // still mounted, but the sshfs process is gone
    QHash<QString, QProcess *> m_probes;
    QList<mounts::SavedSshfs> m_savedMounts;
    QHash<QString, Entry> m_entries;
    QStringList m_order;
    QSet<QString> m_busyIds;
    QHash<QString, QProcess *> m_runningProcs;
    std::map<QString, mounts::TransferLock> m_opLocks;
};

#endif // SSHFSMOUNTPROVIDER_H
