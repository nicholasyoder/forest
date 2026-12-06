// SPDX-License-Identifier: LGPL-3.0-or-later

#include "sshfsmountprovider.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSocketNotifier>
#include <QStandardPaths>

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

namespace {

QByteArray readAllFromFd(int fd) {
    if (fd < 0)
        return {};
    if (::lseek(fd, 0, SEEK_SET) < 0)
        return {};

    QByteArray data;
    char buf[8192];
    for (;;) {
        const ssize_t n = ::read(fd, buf, sizeof(buf));
        if (n > 0) {
            data.append(buf, static_cast<qsizetype>(n));
        } else if (n == 0) {
            break;
        } else if (errno == EINTR) {
            continue;
        } else {
            break;
        }
    }
    return data;
}

QString unescapeMountInfoField(QByteArrayView field) {
    QByteArray out;
    out.reserve(field.size());
    for (qsizetype i = 0; i < field.size(); ++i) {
        if (field.at(i) == '\\' && i + 3 < field.size()) {
            const char c1 = field.at(i + 1);
            const char c2 = field.at(i + 2);
            const char c3 = field.at(i + 3);
            if (c1 >= '0' && c1 <= '7' && c2 >= '0' && c2 <= '7' && c3 >= '0' && c3 <= '7') {
                const int val = ((c1 - '0') << 6) | ((c2 - '0') << 3) | (c3 - '0');
                out.append(static_cast<char>(val));
                i += 3;
                continue;
            }
        }
        out.append(field.at(i));
    }
    return QString::fromUtf8(out);
}

// Resolve symlinks only in parent directories so we never stat() a potentially stalled FUSE mountpoint.
QString canonicalMountTarget(const QString &mountPoint) {
    const QString cleaned = QDir::cleanPath(mountPoint);
    const QFileInfo fi(cleaned);
    const QString parentCanon = QFileInfo(fi.path()).canonicalFilePath();
    if (parentCanon.isEmpty())
        return cleaned;
    return QDir::cleanPath(parentCanon + QLatin1Char('/') + fi.fileName());
}

QString findAskpassExecutable() {
    const QString envAskpass = qEnvironmentVariable("SSH_ASKPASS").trimmed();
    if (!envAskpass.isEmpty()) {
        const QFileInfo fi(envAskpass);
        if (fi.isFile() && fi.isExecutable())
            return fi.absoluteFilePath();
        const QString found = QStandardPaths::findExecutable(envAskpass);
        if (!found.isEmpty())
            return found;
    }

    static const QStringList candidates = {
        QStringLiteral("/usr/libexec/openssh/lxqt-openssh-askpass"),
        QStringLiteral("/usr/libexec/openssh/ssh-askpass"),
        QStringLiteral("/usr/bin/ssh-askpass"),
        QStringLiteral("/usr/libexec/openssh/gnome-ssh-askpass"),
        QStringLiteral("/usr/bin/ksshaskpass")
    };
    for (const QString &path : candidates) {
        const QFileInfo fi(path);
        if (fi.isFile() && fi.isExecutable())
            return path;
    }
    return QString();
}

QString cleanProcessError(const QByteArray &rawOutput, const QString &fallback) {
    const QString text = QString::fromLocal8Bit(rawOutput).trimmed();
    if (text.isEmpty())
        return fallback;
    QStringList lines;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty())
            lines.append(trimmed);
    }
    return lines.isEmpty() ? fallback : lines.join(QLatin1Char('\n'));
}

struct ParsedMountInfoLine {
    QString mountPoint;
    QString fsType;
    QString mountSource;
    QByteArray superOpts;
};

bool parseMountInfoLine(const QByteArray &line, ParsedMountInfoLine *out) {
    if (line.isEmpty())
        return false;
    const QList<QByteArray> fields = line.split(' ');
    if (fields.size() < 9)
        return false;

    qsizetype sepIdx = -1;
    for (qsizetype i = 6; i < fields.size(); ++i) {
        if (fields.at(i) == "-") {
            sepIdx = i;
            break;
        }
    }
    if (sepIdx < 0 || sepIdx + 2 >= fields.size())
        return false;

    out->mountPoint = unescapeMountInfoField(fields.at(4));
    out->fsType = unescapeMountInfoField(fields.at(sepIdx + 1));
    out->mountSource = unescapeMountInfoField(fields.at(sepIdx + 2));
    out->superOpts = (sepIdx + 3 < fields.size()) ? fields.at(sepIdx + 3) : QByteArray();
    return !out->mountPoint.isEmpty();
}

} // namespace

SshfsMountProvider::SshfsMountProvider(QObject *parent) : MountProvider(parent) {
    m_mountInfoFd = ::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC);
    if (m_mountInfoFd < 0) {
        qWarning() << "SshfsMountProvider: failed to open /proc/self/mountinfo:"
                   << QString::fromLocal8Bit(strerror(errno));
        return;
    }

    refreshMountInfo(true);

    // /proc/self/mountinfo signals POLLPRI on mount table changes; reading from offset 0 clears it.
    m_mountInfoNotifier = new QSocketNotifier(m_mountInfoFd, QSocketNotifier::Exception, this);
    connect(m_mountInfoNotifier, &QSocketNotifier::activated,
            this, &SshfsMountProvider::onMountInfoActivated);
}

SshfsMountProvider::~SshfsMountProvider() {
    for (QProcess *proc : std::as_const(m_runningProcs)) {
        if (!proc)
            continue;
        proc->disconnect(this);
        if (proc->state() != QProcess::NotRunning) {
            proc->kill();
            proc->waitForFinished(1000);
        }
    }
    m_runningProcs.clear();
    m_opLocks.clear();

    if (m_mountInfoNotifier) {
        m_mountInfoNotifier->setEnabled(false);
        delete m_mountInfoNotifier;
        m_mountInfoNotifier = nullptr;
    }
    if (m_mountInfoFd >= 0) {
        ::close(m_mountInfoFd);
        m_mountInfoFd = -1;
    }
}

QSet<QString> SshfsMountProvider::readActiveSshfsMountPaths() {
    QSet<QString> paths;
    const int fd = ::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return paths;
    const QByteArray raw = readAllFromFd(fd);
    ::close(fd);

    for (const QByteArray &line : raw.split('\n')) {
        ParsedMountInfoLine parsed;
        if (parseMountInfoLine(line, &parsed) && parsed.fsType == QLatin1String("fuse.sshfs"))
            paths.insert(parsed.mountPoint);
    }
    return paths;
}

void SshfsMountProvider::setConfig(const QList<mounts::SavedSshfs> &savedMounts) {
    m_savedMounts = savedMounts;
    rebuild();
}

QList<mounts::MountItem> SshfsMountProvider::items() const {
    QList<mounts::MountItem> out;
    out.reserve(m_order.size());
    for (const QString &id : m_order) {
        const auto it = m_entries.constFind(id);
        if (it != m_entries.constEnd())
            out.append(it->item);
    }
    return out;
}

void SshfsMountProvider::onMountInfoActivated() {
    refreshMountInfo(false);
}

bool SshfsMountProvider::refreshMountInfo(bool forceRebuild) {
    if (m_mountInfoFd < 0) {
        if (forceRebuild)
            rebuild();
        return false;
    }

    const QByteArray raw = readAllFromFd(m_mountInfoFd);
    const uid_t myUid = ::getuid();

    QSet<QString> nextAllPoints;
    QList<ActiveMount> nextActive;
    QHash<QString, qsizetype> indexByPoint;

    for (const QByteArray &line : raw.split('\n')) {
        ParsedMountInfoLine parsed;
        if (!parseMountInfoLine(line, &parsed))
            continue;
        nextAllPoints.insert(parsed.mountPoint);

        if (parsed.fsType != QLatin1String("fuse.sshfs"))
            continue;

        bool hasUserId = false;
        uid_t mountUid = myUid;
        bool allowOther = false;
        for (const QByteArray &opt : parsed.superOpts.split(',')) {
            if (opt.startsWith("user_id=")) {
                bool ok = false;
                const qulonglong uidVal = opt.mid(8).toULongLong(&ok);
                if (ok) {
                    hasUserId = true;
                    mountUid = static_cast<uid_t>(uidVal);
                }
            } else if (opt == "allow_other") {
                allowOther = true;
            }
        }

        if (hasUserId && mountUid != myUid && !allowOther)
            continue;

        ActiveMount am;
        am.mountPoint = parsed.mountPoint;
        am.mountSource = parsed.mountSource;
        am.canUnmount = !hasUserId || (mountUid == myUid);

        const auto existing = indexByPoint.constFind(am.mountPoint);
        if (existing != indexByPoint.constEnd()) {
            nextActive[*existing] = std::move(am);
        } else {
            indexByPoint.insert(am.mountPoint, nextActive.size());
            nextActive.append(std::move(am));
        }
    }

    m_allMountPoints = std::move(nextAllPoints);
    const bool changed = (nextActive != m_activeMounts);
    m_activeMounts = std::move(nextActive);

    if (changed || forceRebuild)
        rebuild();
    return changed;
}

void SshfsMountProvider::rebuild() {
    QHash<QString, Entry> nextEntries;
    QStringList nextOrder;
    QSet<qsizetype> claimedActive;

    // 1. Saved SSHFS mounts, matched to any active fuse.sshfs mount at the same mountpoint.
    for (const mounts::SavedSshfs &saved : std::as_const(m_savedMounts)) {
        const QString id = QStringLiteral("sshfs:saved:") + saved.id;
        if (nextEntries.contains(id))
            continue;

        const QString cleanTarget = QDir::cleanPath(saved.mountPoint);
        const QString canonTarget = canonicalMountTarget(cleanTarget);
        const ActiveMount *matched = nullptr;
        for (qsizetype i = 0; i < m_activeMounts.size(); ++i) {
            const ActiveMount &am = m_activeMounts.at(i);
            if (am.mountPoint == cleanTarget || am.mountPoint == canonTarget) {
                matched = &am;
                claimedActive.insert(i);
                break;
            }
        }

        mounts::MountItem item;
        item.id = id;
        item.kind = QStringLiteral("sshfs");
        item.name = saved.name.isEmpty()
            ? mounts::defaultSshfsName(saved.host, saved.remotePath, saved.mountPoint)
            : saved.name;
        item.icon = QStringLiteral("folder-remote");
        item.uri = mounts::formatSshfsRemote(saved.user, saved.host, saved.remotePath);
        item.configuredMountPoint = cleanTarget;
        item.saved = true;
        item.removable = true;
        item.mountAtLogin = saved.mountAtLogin;
        item.busy = m_busyIds.contains(id);

        if (matched) {
            item.mounted = true;
            item.mountPath = matched->mountPoint;
            item.canMount = false;
            item.canUnmount = matched->canUnmount;
            item.subtitle = mounts::shortenHomePath(matched->mountPoint);
        } else {
            item.mounted = false;
            item.canMount = true;
            item.canUnmount = false;
            item.subtitle = tr("Not connected");
        }

        Entry entry;
        entry.item = std::move(item);
        entry.saved = saved;
        entry.hasSaved = true;
        nextOrder.append(id);
        nextEntries.insert(id, std::move(entry));
    }

    // 2. Remaining unclaimed active fuse.sshfs mounts (e.g. terminal-mounted).
    for (qsizetype i = 0; i < m_activeMounts.size(); ++i) {
        if (claimedActive.contains(i))
            continue;
        const ActiveMount &am = m_activeMounts.at(i);
        const QString id = QStringLiteral("sshfs:mnt:") + am.mountPoint;
        if (nextEntries.contains(id))
            continue;

        QString user;
        QString host;
        QString remotePath;
        mounts::parseSshfsRemote(am.mountSource, &user, &host, &remotePath);

        mounts::MountItem item;
        item.id = id;
        item.kind = QStringLiteral("sshfs");
        item.name = mounts::defaultSshfsName(host, remotePath, am.mountPoint);
        item.icon = QStringLiteral("folder-remote");
        item.uri = am.mountSource;
        item.mountPath = am.mountPoint;
        item.mounted = true;
        item.busy = m_busyIds.contains(id);
        item.canMount = false;
        item.canUnmount = am.canUnmount;
        item.removable = true;
        item.saved = false;
        item.subtitle = mounts::shortenHomePath(am.mountPoint);

        Entry entry;
        entry.item = std::move(item);
        nextOrder.append(id);
        nextEntries.insert(id, std::move(entry));
    }

    m_entries = std::move(nextEntries);
    m_order = std::move(nextOrder);
    emit itemsChanged();
}

void SshfsMountProvider::setBusy(const QString &id, bool busy) {
    if (busy)
        m_busyIds.insert(id);
    else
        m_busyIds.remove(id);

    auto it = m_entries.find(id);
    if (it != m_entries.end()) {
        it->item.busy = busy;
        emit itemsChanged();
    }
}

void SshfsMountProvider::finishOp(const QString &id, const QString &op, bool ok, const QString &error) {
    m_busyIds.remove(id);
    m_runningProcs.remove(id);
    m_opLocks.erase(id);
    refreshMountInfo(true);
    emit operationFinished(id, op, ok, error);
}

void SshfsMountProvider::mount(const QString &id) {
    const auto it = m_entries.constFind(id);
    if (it == m_entries.constEnd() || !it->hasSaved || it->item.mounted || m_busyIds.contains(id))
        return;

    const mounts::SavedSshfs saved = it->saved;
    const QString sshfsBin = QStandardPaths::findExecutable(QStringLiteral("sshfs"));
    if (sshfsBin.isEmpty()) {
        emit operationFinished(
            id, QStringLiteral("mount"), false,
            tr("sshfs is not installed. Install the fuse-sshfs package to mount SSHFS shares."));
        return;
    }

    refreshMountInfo(false);
    if (const auto refreshed = m_entries.constFind(id);
        refreshed != m_entries.constEnd() && refreshed->item.mounted) {
        emit operationFinished(id, QStringLiteral("mount"), true, QString());
        return;
    }
    const QString cleanTarget = QDir::cleanPath(saved.mountPoint);
    const QString canonTarget = canonicalMountTarget(cleanTarget);
    if (m_allMountPoints.contains(cleanTarget) || m_allMountPoints.contains(canonTarget)) {
        emit operationFinished(
            id, QStringLiteral("mount"), false,
            tr("Another filesystem is already mounted at %1.").arg(cleanTarget));
        return;
    }

    const QFileInfo mpInfo(cleanTarget);
    if (!mpInfo.exists()) {
        if (mpInfo.isSymLink()) {
            emit operationFinished(
                id, QStringLiteral("mount"), false,
                tr("Mount point %1 is a broken symbolic link.").arg(cleanTarget));
            return;
        }
        if (!QDir().mkpath(cleanTarget)) {
            emit operationFinished(
                id, QStringLiteral("mount"), false,
                tr("Could not create mount point %1.").arg(cleanTarget));
            return;
        }
    } else if (!mpInfo.isDir()) {
        emit operationFinished(
            id, QStringLiteral("mount"), false,
            tr("Mount point %1 is not a directory.").arg(cleanTarget));
        return;
    } else {
        const QString resolved = mpInfo.canonicalFilePath();
        const QString home = QDir::cleanPath(QDir::homePath());
        if (!resolved.isEmpty() && (mounts::isProtectedMountPoint(resolved) || resolved == home)) {
            emit operationFinished(
                id, QStringLiteral("mount"), false,
                tr("Mount point %1 resolves to a protected directory.").arg(cleanTarget));
            return;
        }
        if (!QDir(cleanTarget).isEmpty(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot)) {
            emit operationFinished(
                id, QStringLiteral("mount"), false,
                tr("Mount point %1 is not empty.").arg(cleanTarget));
            return;
        }
    }

    QStringList args;
    if (saved.port > 0)
        args << QStringLiteral("-p") << QString::number(saved.port);
    args << QStringLiteral("-o")
         << QStringLiteral("reconnect,ServerAliveInterval=15,ServerAliveCountMax=3,ConnectTimeout=15");

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString askpass = findAskpassExecutable();
    if (!askpass.isEmpty()) {
        env.insert(QStringLiteral("SSH_ASKPASS"), askpass);
        env.insert(QStringLiteral("SSH_ASKPASS_REQUIRE"), QStringLiteral("force"));
    } else {
        args << QStringLiteral("-o") << QStringLiteral("BatchMode=yes");
    }

    args << QStringLiteral("--")
         << mounts::formatSshfsRemote(saved.user, saved.host, saved.remotePath)
         << cleanTarget;

    auto *proc = new QProcess(this);
    proc->setProgram(sshfsBin);
    proc->setArguments(args);
    proc->setProcessEnvironment(env);
    proc->setStandardInputFile(QProcess::nullDevice());
    proc->setProcessChannelMode(QProcess::MergedChannels);

    m_runningProcs.insert(id, proc);
    setBusy(id, true);

    connect(proc, &QProcess::errorOccurred, this, [this, id, proc](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart)
            return;
        const QString msg = tr("Could not start sshfs: %1").arg(proc->errorString());
        proc->deleteLater();
        finishOp(id, QStringLiteral("mount"), false, msg);
    });

    connect(proc, &QProcess::finished, this, [this, id, proc](int exitCode, QProcess::ExitStatus status) {
        const QByteArray output = proc->readAll();
        proc->deleteLater();
        const bool ok = (status == QProcess::NormalExit && exitCode == 0);
        const QString err = ok ? QString()
                               : cleanProcessError(output, tr("sshfs exited with code %1.").arg(exitCode));
        finishOp(id, QStringLiteral("mount"), ok, err);
    });

    proc->start();
}

void SshfsMountProvider::unmount(const QString &id) {
    const auto it = m_entries.constFind(id);
    if (it == m_entries.constEnd() || !it->item.mounted || it->item.mountPath.isEmpty()
        || m_busyIds.contains(id)) {
        return;
    }

    const QString mountPath = it->item.mountPath;
    bool busy = false;
    mounts::TransferLock lock = mounts::TransferLock::tryExclusiveForMount(mountPath, &busy);
    if (busy) {
        emit operationFinished(id, QStringLiteral("unmount"), false,
                               tr("Cannot unmount while a file transfer is in progress."));
        return;
    }

    QString fusermount = QStandardPaths::findExecutable(QStringLiteral("fusermount3"));
    if (fusermount.isEmpty())
        fusermount = QStandardPaths::findExecutable(QStringLiteral("fusermount"));
    if (fusermount.isEmpty()) {
        emit operationFinished(
            id, QStringLiteral("unmount"), false,
            tr("fusermount3 is not installed."));
        return;
    }

    auto *proc = new QProcess(this);
    proc->setProgram(fusermount);
    proc->setArguments({QStringLiteral("-u"), mountPath});
    proc->setStandardInputFile(QProcess::nullDevice());
    proc->setProcessChannelMode(QProcess::MergedChannels);

    m_opLocks[id] = std::move(lock);
    m_runningProcs.insert(id, proc);
    setBusy(id, true);

    connect(proc, &QProcess::errorOccurred, this, [this, id, proc](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart)
            return;
        const QString msg = tr("Could not start fusermount3: %1").arg(proc->errorString());
        proc->deleteLater();
        finishOp(id, QStringLiteral("unmount"), false, msg);
    });

    connect(proc, &QProcess::finished, this, [this, id, proc](int exitCode, QProcess::ExitStatus status) {
        const QByteArray output = proc->readAll();
        proc->deleteLater();
        const bool ok = (status == QProcess::NormalExit && exitCode == 0);
        const QString err = ok ? QString()
                               : cleanProcessError(output, tr("fusermount3 exited with code %1.").arg(exitCode));
        finishOp(id, QStringLiteral("unmount"), ok, err);
    });

    proc->start();
}

void SshfsMountProvider::eject(const QString &id) {
    unmount(id);
}
