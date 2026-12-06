// SPDX-License-Identifier: LGPL-3.0-or-later

#include "transferlock.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

namespace mounts {
namespace {

QString lockDirectory() {
    QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty())
        runtime = QDir::tempPath();
    return QDir(runtime).filePath(QStringLiteral("forest-transfers"));
}

int flockRetry(int fd, int op) {
    for (;;) {
        const int rc = ::flock(fd, op);
        if (rc == 0 || errno != EINTR)
            return rc;
    }
}

} // namespace

TransferLock::~TransferLock() {
    releaseAll();
}

TransferLock::TransferLock(TransferLock &&other) noexcept
    : m_fds(std::move(other.m_fds)) {
    other.m_fds.clear();
}

TransferLock &TransferLock::operator=(TransferLock &&other) noexcept {
    if (this != &other) {
        releaseAll();
        m_fds = std::move(other.m_fds);
        other.m_fds.clear();
    }
    return *this;
}

bool TransferLock::deviceForPath(const QString &path, unsigned long long *devOut) {
    if (path.isEmpty() || !devOut)
        return false;

    QString cur = QDir::cleanPath(path);
    for (int depth = 0; depth < 64 && !cur.isEmpty(); ++depth) {
        struct stat st {};
        if (::stat(QFile::encodeName(cur).constData(), &st) == 0) {
            *devOut = static_cast<unsigned long long>(st.st_dev);
            return true;
        }
        const QString parent = QFileInfo(cur).absolutePath();
        if (parent == cur)
            break;
        cur = parent;
    }
    return false;
}

int TransferLock::openLockFile(unsigned long long dev) {
    const QString dirPath = lockDirectory();
    const QByteArray dirEnc = QFile::encodeName(dirPath);
    if (::mkdir(dirEnc.constData(), 0700) != 0 && errno != EEXIST)
        return -1;

    const dev_t d = static_cast<dev_t>(dev);
    const QString filePath = dirPath
        + QStringLiteral("/dev-%1-%2.lock").arg(::major(d)).arg(::minor(d));
    return ::open(QFile::encodeName(filePath).constData(),
                  O_RDWR | O_CREAT | O_CLOEXEC, 0600);
}

void TransferLock::holdForPaths(const QStringList &paths) {
    std::vector<unsigned long long> devs;
    devs.reserve(static_cast<size_t>(paths.size()));
    for (const QString &p : paths) {
        unsigned long long dev = 0;
        if (deviceForPath(p, &dev))
            devs.push_back(dev);
    }
    std::sort(devs.begin(), devs.end());
    devs.erase(std::unique(devs.begin(), devs.end()), devs.end());

    for (unsigned long long dev : devs) {
        bool alreadyHeld = false;
        for (const HeldFd &h : m_fds) {
            if (h.dev == dev) {
                alreadyHeld = true;
                break;
            }
        }
        if (alreadyHeld)
            continue;

        const int fd = openLockFile(dev);
        if (fd < 0)
            continue;
        if (flockRetry(fd, LOCK_SH) != 0) {
            ::close(fd);
            continue;
        }
        m_fds.push_back({dev, fd});
    }
}

void TransferLock::holdForPath(const QString &path) {
    holdForPaths({path});
}

void TransferLock::releaseAll() {
    for (const HeldFd &h : m_fds) {
        if (h.fd >= 0) {
            flockRetry(h.fd, LOCK_UN);
            ::close(h.fd);
        }
    }
    m_fds.clear();
}

TransferLock TransferLock::tryExclusiveForMount(const QString &mountPath, bool *busyOut) {
    if (mountPath.isEmpty()) {
        if (busyOut)
            *busyOut = false;
        return {};
    }
    return tryExclusiveForMounts({mountPath}, busyOut);
}

TransferLock TransferLock::tryExclusiveForMounts(const QStringList &mountPaths, bool *busyOut) {
    if (busyOut)
        *busyOut = false;

    std::vector<unsigned long long> devs;
    devs.reserve(static_cast<size_t>(mountPaths.size()));
    for (const QString &mp : mountPaths) {
        if (mp.isEmpty())
            continue;
        struct stat st {};
        if (::stat(QFile::encodeName(mp).constData(), &st) == 0)
            devs.push_back(static_cast<unsigned long long>(st.st_dev));
    }
    std::sort(devs.begin(), devs.end());
    devs.erase(std::unique(devs.begin(), devs.end()), devs.end());

    TransferLock lock;
    for (unsigned long long dev : devs) {
        const int fd = openLockFile(dev);
        if (fd < 0)
            continue;
        if (flockRetry(fd, LOCK_EX | LOCK_NB) != 0) {
            const int err = errno;
            ::close(fd);
            if (err == EWOULDBLOCK) {
                lock.releaseAll();
                if (busyOut)
                    *busyOut = true;
                return {};
            }
            continue;
        }
        lock.m_fds.push_back({dev, fd});
    }
    return lock;
}

} // namespace mounts
