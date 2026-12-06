// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TRANSFERLOCK_H
#define TRANSFERLOCK_H

#include <QString>
#include <QStringList>

#include <vector>

namespace mounts {

// Shared flock(2) leases in $XDG_RUNTIME_DIR/forest-transfers/ keyed by the
// target filesystem's st_dev, coordinating active file transfers (LOCK_SH)
// with unmount/eject requests (non-blocking LOCK_EX).
class TransferLock {
public:
    TransferLock() = default;
    ~TransferLock();

    TransferLock(const TransferLock &) = delete;
    TransferLock &operator=(const TransferLock &) = delete;
    TransferLock(TransferLock &&other) noexcept;
    TransferLock &operator=(TransferLock &&other) noexcept;

    // Acquire shared leases in sorted st_dev order to avoid deadlock if another thread holds LOCK_EX.
    void holdForPaths(const QStringList &paths);
    void holdForPath(const QString &path);
    void releaseAll();

    // Tries an exclusive non-blocking lock on the filesystem at mountPath.
    // Returns an active lock if idle; returns an invalid lock with *busyOut = true
    // if a transfer currently holds a shared lease on that filesystem.
    static TransferLock tryExclusiveForMount(const QString &mountPath, bool *busyOut = nullptr);
    static TransferLock tryExclusiveForMounts(const QStringList &mountPaths, bool *busyOut = nullptr);

    bool isHeld() const { return !m_fds.empty(); }

private:
    struct HeldFd {
        unsigned long long dev = 0;
        int fd = -1;
    };

    static bool deviceForPath(const QString &path, unsigned long long *devOut);
    static int openLockFile(unsigned long long dev);

    std::vector<HeldFd> m_fds;
};

} // namespace mounts

#endif // TRANSFERLOCK_H
