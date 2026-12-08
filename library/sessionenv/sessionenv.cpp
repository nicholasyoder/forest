// SPDX-License-Identifier: LGPL-3.0-or-later

#include "sessionenv.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace sessionenv {

namespace {

constexpr qint64 kMaxMarkerBytes = 64;
constexpr qsizetype kMaxDisplayNameLen = 128;

bool isValidEnvValue(const QString &value)
{
    for (const QChar ch : value) {
        if (ch == u'\0' || ch == u'\n' || ch == u'\r')
            return false;
    }
    return true;
}

bool isValidEnvKey(const QString &key)
{
    if (key.isEmpty())
        return false;
    for (const QChar ch : key) {
        if (ch == u'=' || ch == u'\0' || ch == u'\n' || ch == u'\r')
            return false;
    }
    return true;
}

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

bool writeAll(int fd, const QByteArray &data)
{
    qsizetype written = 0;
    while (written < data.size()) {
        const ssize_t n = write(fd, data.constData() + written, size_t(data.size() - written));
        if (n > 0) {
            written += n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            return false;
        }
    }
    return true;
}

bool isProcessAlive(qint64 pid)
{
    if (pid <= 0)
        return false;
    return kill(static_cast<pid_t>(pid), 0) == 0 || errno == EPERM;
}

void watchPendingReply(const QDBusPendingCall &call, const char *label, bool ignoreMissingService)
{
    if (!QCoreApplication::instance())
        return;
    auto *watcher = new QDBusPendingCallWatcher(call, QCoreApplication::instance());
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher,
                     [label, ignoreMissingService](QDBusPendingCallWatcher *w) {
        if (w->isError()) {
            const QDBusError err = w->error();
            const bool missing = ignoreMissingService
                && (err.type() == QDBusError::ServiceUnknown
                    || err.name() == QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner"));
            if (!missing)
                qWarning() << label << "failed:" << err.message();
        }
        w->deleteLater();
    });
}

} // namespace

QString markerFilename(const QString &waylandDisplay)
{
    if (waylandDisplay.isEmpty() || waylandDisplay.size() > kMaxDisplayNameLen
        || waylandDisplay == QLatin1String(".") || waylandDisplay == QLatin1String("..")) {
        return {};
    }
    for (const QChar ch : waylandDisplay) {
        const ushort u = ch.unicode();
        const bool ok = (u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z')
                     || (u >= '0' && u <= '9') || u == '.' || u == '_' || u == '-';
        if (!ok)
            return {};
    }
    return QStringLiteral("forest-session-env.") + waylandDisplay;
}

bool writeActivationEnvMarker(const QString &runtimeDir, const QString &waylandDisplay, qint64 pid)
{
    if (pid <= 0)
        return false;
    const QString name = markerFilename(waylandDisplay);
    if (name.isEmpty())
        return false;
    const int dirFd = openPrivateRuntimeDir(runtimeDir);
    if (dirFd < 0)
        return false;

    static std::atomic<quint32> seq{0};
    char tmpName[96];
    std::snprintf(tmpName, sizeof(tmpName), ".forest-session-env.tmp.%ld.%u",
                  static_cast<long>(getpid()), ++seq);

    const int fd = openat(dirFd, tmpName, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        close(dirFd);
        return false;
    }

    const QByteArray payload = QByteArray::number(pid) + '\n';
    const bool wrote = writeAll(fd, payload);
    const bool closed = (close(fd) == 0);
    const QByteArray target = QFile::encodeName(name);
    const bool renamed = wrote && closed && (renameat(dirFd, tmpName, dirFd, target.constData()) == 0);
    if (!renamed)
        unlinkat(dirFd, tmpName, 0);
    close(dirFd);
    return renamed;
}

bool removeActivationEnvMarker(const QString &runtimeDir, const QString &waylandDisplay)
{
    const QString name = markerFilename(waylandDisplay);
    if (name.isEmpty())
        return false;
    const int dirFd = openPrivateRuntimeDir(runtimeDir);
    if (dirFd < 0)
        return false;

    const QByteArray target = QFile::encodeName(name);
    // Verify it is a regular UID-owned file so a planted symlink is never unlinked.
    const int fd = openat(dirFd, target.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        close(dirFd);
        return false;
    }
    struct stat st{};
    const bool ok = (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == geteuid());
    close(fd);
    const bool removed = ok && (unlinkat(dirFd, target.constData(), 0) == 0);
    close(dirFd);
    return removed;
}

bool hasActiveSessionEnvMarker(const QString &runtimeDir, const QString &waylandDisplay)
{
    const QString name = markerFilename(waylandDisplay);
    if (name.isEmpty())
        return false;
    const int dirFd = openPrivateRuntimeDir(runtimeDir);
    if (dirFd < 0)
        return false;

    const QByteArray target = QFile::encodeName(name);
    const int fd = openat(dirFd, target.constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    close(dirFd);
    if (fd < 0)
        return false;

    struct stat st{};
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != geteuid() || st.st_size > kMaxMarkerBytes) {
        close(fd);
        return false;
    }

    QByteArray buf;
    char chunk[64];
    for (;;) {
        const ssize_t n = read(fd, chunk, sizeof(chunk));
        if (n > 0) {
            if (buf.size() + n > kMaxMarkerBytes) {
                close(fd);
                return false;
            }
            buf.append(chunk, static_cast<qsizetype>(n));
        } else if (n == 0) {
            break;
        } else if (errno != EINTR) {
            close(fd);
            return false;
        }
    }
    close(fd);

    bool ok = false;
    const qint64 pid = buf.trimmed().toLongLong(&ok);
    return ok && isProcessAlive(pid);
}

bool isCurrentSessionActivationOwner()
{
    return hasActiveSessionEnvMarker(
        qEnvironmentVariable("XDG_RUNTIME_DIR"),
        qEnvironmentVariable("WAYLAND_DISPLAY"));
}

QString defaultCursorIndexPath()
{
    return QDir::home().filePath(QStringLiteral(".icons/default/index.theme"));
}

CursorConfig readCursorConfig(const QString &indexPath)
{
    CursorConfig cfg;
    // Read directly rather than via QSettings: avoids QConfFile mtime+size caching and comma splitting.
    QFile file(indexPath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return cfg;

    bool inSection = false;
    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')) || line.startsWith(QLatin1Char(';')))
            continue;
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            inSection = (line == QLatin1String("[Icon Theme]"));
            continue;
        }
        if (!inSection)
            continue;
        const qsizetype eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString key = line.left(eq).trimmed();
        const QString val = line.mid(eq + 1).trimmed();
        if (key == QLatin1String("Inherits")) {
            const QString first = val.section(QLatin1Char(','), 0, 0).trimmed();
            if (!first.isEmpty())
                cfg.theme = first;
        } else if (key == QLatin1String("Size")) {
            bool ok = false;
            const int parsed = val.toInt(&ok);
            if (ok && parsed > 0)
                cfg.size = parsed;
        }
    }
    return cfg;
}

bool writeCursorConfig(const QString &indexPath, const QString &theme, int size)
{
    if (theme.isEmpty() || !isValidEnvValue(theme) || size <= 0)
        return false;
    const QString dirPath = QFileInfo(indexPath).absolutePath();
    if (!QDir().mkpath(dirPath))
        return false;

    // Atomic save so Biome's index.theme watcher never reads a truncated file.
    QSaveFile out(indexPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    QTextStream ts(&out);
    ts << "[Icon Theme]\n"
       << "Name=Default\n"
       << "Comment=Default cursor theme\n"
       << "Inherits=" << theme << "\n"
       << "Size=" << size << "\n";
    ts.flush();
    return out.commit();
}

void applyCursorEnvToProcess(const QString &theme, int size)
{
    if (!theme.isEmpty() && isValidEnvValue(theme))
        qputenv("XCURSOR_THEME", theme.toUtf8());
    if (size > 0)
        qputenv("XCURSOR_SIZE", QByteArray::number(size));
}

bool applyCursorEnv(QProcessEnvironment &env, const QString &indexPath)
{
    const CursorConfig cfg = readCursorConfig(indexPath);
    bool applied = false;
    if (!cfg.theme.isEmpty() && isValidEnvValue(cfg.theme)) {
        env.insert(QStringLiteral("XCURSOR_THEME"), cfg.theme);
        applied = true;
    }
    if (cfg.size > 0) {
        env.insert(QStringLiteral("XCURSOR_SIZE"), QString::number(cfg.size));
        applied = true;
    }
    return applied;
}

bool syncProcessCursorEnvFromIndex(const QString &indexPath)
{
    const CursorConfig cfg = readCursorConfig(indexPath);
    if (cfg.theme.isEmpty() && cfg.size <= 0)
        return false;
    applyCursorEnvToProcess(cfg.theme, cfg.size);
    return true;
}

bool pushActivationEnvironment(const QMap<QString, QString> &vars,
                               const QDBusConnection &bus,
                               bool waitForReply)
{
    if (vars.isEmpty() || !bus.isConnected())
        return false;

    QDBusArgument envMap;
    envMap.beginMap(QMetaType::fromType<QString>(), QMetaType::fromType<QString>());
    QStringList systemdAssignments;
    systemdAssignments.reserve(vars.size());

    for (auto it = vars.cbegin(); it != vars.cend(); ++it) {
        if (!isValidEnvKey(it.key()) || !isValidEnvValue(it.value()))
            return false;
        envMap.beginMapEntry();
        envMap << it.key() << it.value();
        envMap.endMapEntry();
        systemdAssignments.append(it.key() + QLatin1Char('=') + it.value());
    }
    envMap.endMap();

    QDBusMessage dbusMsg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("/org/freedesktop/DBus"),
        QStringLiteral("org.freedesktop.DBus"),
        QStringLiteral("UpdateActivationEnvironment"));
    dbusMsg << QVariant::fromValue(envMap);

    QDBusMessage sdMsg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.systemd1"),
        QStringLiteral("/org/freedesktop/systemd1"),
        QStringLiteral("org.freedesktop.systemd1.Manager"),
        QStringLiteral("SetEnvironment"));
    sdMsg.setAutoStartService(false);
    sdMsg << systemdAssignments;

    if (waitForReply) {
        const QDBusMessage dbusReply = bus.call(dbusMsg);
        const bool dbusOk = (dbusReply.type() != QDBusMessage::ErrorMessage);
        if (!dbusOk)
            qWarning() << "DBus UpdateActivationEnvironment failed:" << dbusReply.errorMessage();
        const QDBusMessage sdReply = bus.call(sdMsg);
        if (sdReply.type() == QDBusMessage::ErrorMessage) {
            const QString errName = sdReply.errorName();
            if (errName != QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown")
                && errName != QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner")) {
                qWarning() << "systemd SetEnvironment failed:" << sdReply.errorMessage();
            }
        }
        return dbusOk;
    }

    watchPendingReply(bus.asyncCall(dbusMsg), "DBus UpdateActivationEnvironment", false);
    watchPendingReply(bus.asyncCall(sdMsg), "systemd SetEnvironment", true);
    return true;
}

bool pushCursorActivationEnvironment(const QString &theme, int size,
                                     const QString &runtimeDir,
                                     const QString &waylandDisplay,
                                     const QDBusConnection &bus,
                                     bool waitForReply)
{
    if (theme.isEmpty() || !isValidEnvValue(theme) || size <= 0)
        return false;
    if (!hasActiveSessionEnvMarker(runtimeDir, waylandDisplay))
        return false;

    const QMap<QString, QString> vars = {
        {QStringLiteral("XCURSOR_THEME"), theme},
        {QStringLiteral("XCURSOR_SIZE"), QString::number(size)},
    };
    return pushActivationEnvironment(vars, bus, waitForReply);
}

} // namespace sessionenv
