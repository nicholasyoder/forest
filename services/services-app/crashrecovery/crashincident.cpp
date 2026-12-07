// SPDX-License-Identifier: LGPL-3.0-or-later

#include "crashincident.h"

#include <QFile>

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

namespace crashincident {

namespace {

constexpr qint64 kMaxIncidentBytes = 4096;
constexpr qint64 kMaxLockerMarkerBytes = 256;

int openPrivateRuntimeDir(const QString &runtimeDir)
{
    if (runtimeDir.isEmpty() || !runtimeDir.startsWith(QLatin1Char('/')))
        return -1;
    const QByteArray encoded = QFile::encodeName(runtimeDir);
    const int fd = open(encoded.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return -1;

    struct stat st{};
    if (fstat(fd, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() || (st.st_mode & 0077) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

enum class ReadStatus { Ok, Missing, Invalid };

ReadStatus readRegularOwnedFile(int dirFd, const char *name, qint64 maxBytes, QByteArray &out)
{
    out.clear();
    const int fd = openat(dirFd, name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return errno == ENOENT ? ReadStatus::Missing : ReadStatus::Invalid;

    struct stat st{};
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || st.st_size > maxBytes) {
        close(fd);
        return ReadStatus::Invalid;
    }

    QByteArray buf;
    buf.reserve(static_cast<qsizetype>(st.st_size));
    char chunk[512];
    for (;;) {
        const ssize_t n = read(fd, chunk, sizeof(chunk));
        if (n > 0) {
            if (buf.size() + n > maxBytes) {
                close(fd);
                return ReadStatus::Invalid;
            }
            buf.append(chunk, static_cast<qsizetype>(n));
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            close(fd);
            return ReadStatus::Invalid;
        }
    }
    close(fd);
    out = std::move(buf);
    return ReadStatus::Ok;
}

} // namespace

bool parseIncident(QByteArrayView data, CrashIncident &out)
{
    CrashIncident parsed;
    bool hasCount = false;

    qsizetype pos = 0;
    while (pos < data.size()) {
        qsizetype end = data.indexOf('\n', pos);
        if (end < 0)
            end = data.size();
        QByteArrayView line = data.sliced(pos, end - pos);
        if (line.endsWith('\r'))
            line.chop(1);
        pos = end + 1;

        if (line.isEmpty())
            continue;
        const qsizetype eq = line.indexOf('=');
        if (eq <= 0)
            return false;

        const QByteArrayView key = line.sliced(0, eq);
        const QByteArrayView val = line.sliced(eq + 1);

        if (key == "timestamp") {
            parsed.timestamp = QString::fromUtf8(val);
        } else if (key == "epoch") {
            bool ok = false;
            const qint64 v = val.toLongLong(&ok);
            if (!ok || v < 0)
                return false;
            parsed.epoch = v;
        } else if (key == "display") {
            parsed.display = QString::fromUtf8(val);
        } else if (key == "supervisor_pid") {
            bool ok = false;
            const qint64 v = val.toLongLong(&ok);
            if (!ok || v <= 0)
                return false;
            parsed.supervisorPid = v;
        } else if (key == "signal") {
            bool ok = false;
            const int v = val.toInt(&ok);
            if (!ok || v < 0)
                return false;
            parsed.signal = v;
        } else if (key == "exit_status") {
            bool ok = false;
            const int v = val.toInt(&ok);
            if (!ok || v < -1)
                return false;
            parsed.exitStatus = v;
        } else if (key == "count") {
            bool ok = false;
            const qulonglong v = val.toULongLong(&ok);
            if (!ok || v == 0 || v > std::numeric_limits<quint32>::max())
                return false;
            parsed.count = static_cast<quint32>(v);
            hasCount = true;
        }
    }

    if (!hasCount || parsed.display.isEmpty())
        return false;

    out = std::move(parsed);
    return true;
}

bool isLockerMarkerActive(const QString &runtimeDir, const QByteArray &sessionId)
{
    const int dirFd = openPrivateRuntimeDir(runtimeDir);
    if (dirFd < 0)
        return false;

    QByteArray content;
    const ReadStatus st = readRegularOwnedFile(dirFd, kLockerMarkerFilename, kMaxLockerMarkerBytes, content);
    close(dirFd);
    return st == ReadStatus::Ok && content == sessionId;
}

ClaimResult claimIncident(const QString &runtimeDir, const QString &expectedDisplay, CrashIncident &out)
{
    const int dirFd = openPrivateRuntimeDir(runtimeDir);
    if (dirFd < 0)
        return ClaimResult::Invalid;

    // Peek first so we never touch symlinks, untrusted files, or another display's marker.
    QByteArray peekBuf;
    const ReadStatus peekStatus = readRegularOwnedFile(dirFd, kIncidentFilename, kMaxIncidentBytes, peekBuf);
    if (peekStatus == ReadStatus::Missing) {
        close(dirFd);
        return ClaimResult::None;
    }
    if (peekStatus == ReadStatus::Invalid) {
        close(dirFd);
        return ClaimResult::Invalid;
    }

    CrashIncident peeked;
    if (parseIncident(peekBuf, peeked)
        && !expectedDisplay.isEmpty()
        && peeked.display != expectedDisplay) {
        close(dirFd);
        return ClaimResult::IgnoredForeignDisplay;
    }

    static std::atomic<quint32> seq{0};
    char claimedName[96];
    std::snprintf(claimedName, sizeof(claimedName), ".%s.claimed.%ld.%u",
                  kIncidentFilename, static_cast<long>(getpid()), ++seq);

    if (renameat(dirFd, kIncidentFilename, dirFd, claimedName) != 0) {
        const int err = errno;
        close(dirFd);
        return err == ENOENT ? ClaimResult::None : ClaimResult::Invalid;
    }

    QByteArray claimedBuf;
    const ReadStatus claimedStatus = readRegularOwnedFile(dirFd, claimedName, kMaxIncidentBytes, claimedBuf);
    if (claimedStatus != ReadStatus::Ok) {
        unlinkat(dirFd, claimedName, 0);
        close(dirFd);
        return ClaimResult::Invalid;
    }

    CrashIncident parsed;
    if (!parseIncident(claimedBuf, parsed)) {
        unlinkat(dirFd, claimedName, 0);
        close(dirFd);
        return ClaimResult::Invalid;
    }

    // If another display raced in between peek and renameat, try to put it back intact.
    if (!expectedDisplay.isEmpty() && parsed.display != expectedDisplay) {
        if (renameat2(dirFd, claimedName, dirFd, kIncidentFilename, RENAME_NOREPLACE) != 0)
            unlinkat(dirFd, claimedName, 0);
        close(dirFd);
        return ClaimResult::IgnoredForeignDisplay;
    }

    unlinkat(dirFd, claimedName, 0);
    close(dirFd);
    out = std::move(parsed);
    return ClaimResult::Claimed;
}

QString signalName(int sig)
{
    switch (sig) {
    case SIGILL:  return QStringLiteral("SIGILL");
    case SIGTRAP: return QStringLiteral("SIGTRAP");
    case SIGABRT: return QStringLiteral("SIGABRT");
    case SIGBUS:  return QStringLiteral("SIGBUS");
    case SIGFPE:  return QStringLiteral("SIGFPE");
    case SIGKILL: return QStringLiteral("SIGKILL");
    case SIGSEGV: return QStringLiteral("SIGSEGV");
    case SIGTERM: return QStringLiteral("SIGTERM");
    case SIGSYS:  return QStringLiteral("SIGSYS");
    default:      return {};
    }
}

QString formatSummary(const CrashIncident &incident)
{
    if (incident.count <= 1)
        return QStringLiteral("Compositor recovered from a crash");
    return QStringLiteral("Compositor recovered from %1 crashes").arg(incident.count);
}

QString formatBody(const CrashIncident &incident)
{
    QString cause;
    if (incident.signal > 0) {
        const QString name = signalName(incident.signal);
        cause = name.isEmpty()
            ? QStringLiteral("signal %1").arg(incident.signal)
            : QStringLiteral("signal %1 (%2)").arg(incident.signal).arg(name);
    } else if (incident.exitStatus >= 0) {
        cause = QStringLiteral("exit status %1").arg(incident.exitStatus);
    }

    QString lead;
    if (incident.count <= 1) {
        lead = cause.isEmpty()
            ? QStringLiteral("Biome restarted automatically after an unexpected exit.")
            : QStringLiteral("Biome restarted automatically after exiting with %1.").arg(cause);
    } else {
        lead = cause.isEmpty()
            ? QStringLiteral("Biome restarted automatically after %1 unexpected exits.").arg(incident.count)
            : QStringLiteral("Biome restarted automatically (%1 crashes; latest: %2).").arg(incident.count).arg(cause);
    }

    return lead + QStringLiteral(" Qt applications reconnect automatically; other windows may need to be reopened.");
}

} // namespace crashincident
