// SPDX-License-Identifier: LGPL-3.0-or-later

#include "sessionapp.h"
#include "supervisedprocess.h"
#include "sessionenv.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCall>
#include <QDBusVariant>
#include <QDebug>
#include <QFile>
#include <QHash>
#include <QProcess>
#include <QVariantMap>

#include <cerrno>
#include <cstddef>
#include <cstring>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <qt6xdg/XdgAutoStart>

namespace {

bool canConnectUnixSocket(const QByteArray &path, bool abstract = false)
{
    if (path.isEmpty())
        return false;

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    socklen_t len = 0;
    if (abstract) {
        if (size_t(path.size()) + 1 > sizeof(addr.sun_path))
            return false;
        addr.sun_path[0] = '\0';
        std::memcpy(addr.sun_path + 1, path.constData(), size_t(path.size()));
        len = socklen_t(offsetof(sockaddr_un, sun_path) + 1 + size_t(path.size()));
    } else {
        if (size_t(path.size()) >= sizeof(addr.sun_path))
            return false;
        std::memcpy(addr.sun_path, path.constData(), size_t(path.size()) + 1);
        len = socklen_t(offsetof(sockaddr_un, sun_path) + size_t(path.size()) + 1);
    }

    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0)
        return false;
    const int rc = connect(fd, reinterpret_cast<const sockaddr *>(&addr), len);
    const bool live = (rc == 0 || errno == EAGAIN || errno == EINPROGRESS);
    close(fd);
    return live;
}

bool isWaylandDisplayLive(const QString &display)
{
    if (display.isEmpty())
        return false;
    QString socketPath = display;
    if (!socketPath.startsWith('/')) {
        const QString runtimeDir = qEnvironmentVariable("XDG_RUNTIME_DIR");
        if (runtimeDir.isEmpty())
            return false;
        socketPath = runtimeDir + '/' + display;
    }
    return canConnectUnixSocket(QFile::encodeName(socketPath));
}

bool isX11DisplayLive(const QString &display)
{
    QStringView spec(display);
    if (spec.startsWith(u"unix:"))
        spec = spec.mid(4);
    if (!spec.startsWith(u':'))
        return false;
    spec = spec.mid(1);
    const qsizetype dot = spec.indexOf(u'.');
    if (dot >= 0)
        spec = spec.left(dot);
    bool ok = false;
    const int num = spec.toInt(&ok);
    if (!ok || num < 0)
        return false;
    const QByteArray path = QByteArrayLiteral("/tmp/.X11-unix/X") + QByteArray::number(num);
    return canConnectUnixSocket(path, false) || canConnectUnixSocket(path, true);
}

bool querySystemdUserEnv(QHash<QString, QString> &out)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()->isServiceRegistered("org.freedesktop.systemd1"))
        return false;

    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.systemd1", "/org/freedesktop/systemd1",
        "org.freedesktop.DBus.Properties", "Get");
    msg << QStringLiteral("org.freedesktop.systemd1.Manager") << QStringLiteral("Environment");
    const QDBusMessage reply = bus.call(msg);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return false;

    const QStringList entries = reply.arguments().at(0).value<QDBusVariant>().variant().toStringList();
    for (const QString &entry : entries) {
        const qsizetype eq = entry.indexOf(u'=');
        if (eq > 0)
            out.insert(entry.left(eq), entry.mid(eq + 1));
    }
    return true;
}

QString conflictingLogindSession()
{
    QDBusConnection sys = QDBusConnection::systemBus();
    if (!sys.isConnected())
        return {};

    QDBusMessage msg = QDBusMessage::createMethodCall(
        "org.freedesktop.login1", "/org/freedesktop/login1/user/self",
        "org.freedesktop.DBus.Properties", "Get");
    msg << QStringLiteral("org.freedesktop.login1.User") << QStringLiteral("Sessions");
    const QDBusMessage reply = sys.call(msg);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return {};

    const QString ourSessionId = qEnvironmentVariable("XDG_SESSION_ID");
    const QString ourVtnr = qEnvironmentVariable("XDG_VTNR");

    const QDBusVariant prop = reply.arguments().at(0).value<QDBusVariant>();
    if (!prop.variant().canConvert<QDBusArgument>())
        return {};
    const QDBusArgument arg = prop.variant().value<QDBusArgument>();
    arg.beginArray();
    while (!arg.atEnd()) {
        QString id;
        QDBusObjectPath path;
        arg.beginStructure();
        arg >> id >> path;
        arg.endStructure();

        if (!ourSessionId.isEmpty() && id == ourSessionId)
            continue;

        QDBusMessage getAll = QDBusMessage::createMethodCall(
            "org.freedesktop.login1", path.path(),
            "org.freedesktop.DBus.Properties", "GetAll");
        getAll << QStringLiteral("org.freedesktop.login1.Session");
        const QDBusMessage sReply = sys.call(getAll);
        if (sReply.type() != QDBusMessage::ReplyMessage || sReply.arguments().isEmpty())
            continue;

        const QVariantMap props = qdbus_cast<QVariantMap>(sReply.arguments().at(0));
        if (props.value("Class").toString() != QLatin1String("user"))
            continue;
        const QString type = props.value("Type").toString();
        if (type != QLatin1String("wayland") && type != QLatin1String("x11"))
            continue;
        const QString state = props.value("State").toString();
        if (state != QLatin1String("active") && state != QLatin1String("online"))
            continue;

        const quint32 vtNr = props.value("VTNr").toUInt();
        if (ourSessionId.isEmpty() && !ourVtnr.isEmpty() && vtNr != 0
            && QString::number(vtNr) == ourVtnr)
            continue;

        arg.endArray();
        return vtNr != 0
            ? QStringLiteral("logind session %1 (%2 on VT %3)").arg(id, type).arg(vtNr)
            : QStringLiteral("logind session %1 (%2)").arg(id, type);
    }
    arg.endArray();
    return {};
}

} // namespace

SessionApp::SessionApp(){
    settings = new QSettings("Forest", "Session");
}

SessionApp::~SessionApp(){
    stopSession();
    delete settings;
}

void SessionApp::setupActivationEnvironment()
{
    // Consumed here before --all so the internal marker never leaks into D-Bus/systemd or apps.
    targetMarker = qEnvironmentVariable("FOREST_SESSION_TARGET_MARKER");
    if (!targetMarker.isEmpty())
        qunsetenv("FOREST_SESSION_TARGET_MARKER");

    const QString waylandDisplay = qEnvironmentVariable("WAYLAND_DISPLAY");
    if (waylandDisplay.isEmpty()) {
        qWarning() << "WAYLAND_DISPLAY is not set; skipping activation environment import and forest-session.target";
        return;
    }

    QHash<QString, QString> systemdEnv;
    const bool hasSystemd = querySystemdUserEnv(systemdEnv);
    const QString ourDisplay = qEnvironmentVariable("DISPLAY");

    // Shared per-user systemd/D-Bus guard: don't clobber an active session on another VT or outer host.
    QString conflict;
    if (hasSystemd) {
        const QString existingWayland = systemdEnv.value("WAYLAND_DISPLAY");
        if (!existingWayland.isEmpty() && existingWayland != waylandDisplay && isWaylandDisplayLive(existingWayland))
            conflict = QStringLiteral("active Wayland display %1").arg(existingWayland);
        else {
            const QString existingDisplay = systemdEnv.value("DISPLAY");
            if (!existingDisplay.isEmpty() && existingDisplay != ourDisplay && isX11DisplayLive(existingDisplay))
                conflict = QStringLiteral("active X11 display %1").arg(existingDisplay);
        }
    }
    if (conflict.isEmpty() && hasSystemd)
        conflict = conflictingLogindSession();

    if (!conflict.isEmpty()) {
        qWarning() << "Conflicting graphical session detected (" << conflict
                   << "); skipping activation environment import and forest-session.target";
        return;
    }

    // Export session env (including WAYLAND_DISPLAY and DISPLAY) before starting forest-session.target
    // so portal services and graphical-session.target units see both displays on activation.
    QStringList envArgs;
    if (hasSystemd)
        envArgs << "--systemd";
    envArgs << "--all";
    if (QProcess::execute("dbus-update-activation-environment", envArgs) != 0) {
        qWarning() << "Failed to export session environment to the activation environment";
    } else if (sessionenv::writeActivationEnvMarker(qEnvironmentVariable("XDG_RUNTIME_DIR"),
                                                    waylandDisplay,
                                                    QCoreApplication::applicationPid())) {
        activationEnvDisplay = waylandDisplay;
    }

    if (!hasSystemd)
        return;

    if (ourDisplay.isEmpty() && systemdEnv.contains("DISPLAY"))
        QProcess::execute("systemctl", {"--user", "unset-environment", "DISPLAY"});

    if (QProcess::execute("systemctl", {"--user", "start", "--no-block", "forest-session.target"}) == 0) {
        ownsSessionTarget = true;
        if (!targetMarker.isEmpty()) {
            QFile marker(targetMarker);
            if (marker.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                marker.write(QByteArray::number(QCoreApplication::applicationPid()) + '\n');
                if (!activationEnvDisplay.isEmpty())
                    marker.write(activationEnvDisplay.toUtf8() + '\n');
            }
        }
    } else {
        qWarning() << "Failed to start forest-session.target";
    }
}

void SessionApp::startSession(){
    setupActivationEnvironment();

    // The PAM-started keyring daemon exits after a few idle minutes; activating
    // org.freedesktop.secrets now makes a daemon attach to it and keep it unlocked.
    QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(
        "org.freedesktop.secrets", "/org/freedesktop/secrets", "org.freedesktop.DBus.Peer", "Ping"));

    // Displays it turned off stay dark without the locker; the shell is nothing without forest.
    auto *forest = new SupervisedProcess("forest", 1000, this);
    auto *locker = new SupervisedProcess("forest-locker", 0, this);
    supervised = {forest, locker};
    forest->start();
    locker->start();
    launch_autostart_commands();
    launch_autostart_xdg();
}

void SessionApp::stopSession()
{
    for (SupervisedProcess *proc : std::as_const(supervised))
        proc->stop();
    for (SupervisedProcess *proc : std::as_const(supervised))
        proc->waitForStopped(500);
    supervised.clear();

    if (!activationEnvDisplay.isEmpty()) {
        sessionenv::removeActivationEnvMarker(qEnvironmentVariable("XDG_RUNTIME_DIR"), activationEnvDisplay);
        activationEnvDisplay.clear();
    }

    if (!ownsSessionTarget)
        return;
    ownsSessionTarget = false;
    if (!targetMarker.isEmpty())
        QFile::remove(targetMarker);
    // --no-block: Biome may be waiting on us in waitpid() before tearing down clients, so
    // a synchronous stop could wait on a Wayland portal trying to sync on exit.
    QProcess::execute("systemctl", {"--user", "stop", "--no-block", "forest-session.target"});
    QProcess::execute("systemctl", {"--user", "unset-environment", "WAYLAND_DISPLAY", "DISPLAY", "QT_WAYLAND_RECONNECT"});
}

void SessionApp::launch_autostart_commands(){
    settings->beginGroup("Autostart");
    QStringList items = settings->childGroups();
    foreach(QString item, items){
        settings->beginGroup(item);
        QString command = settings->value("command").toString();
        startProcess(command);
        settings->endGroup();
    }
    settings->endGroup();
}

void SessionApp::launch_autostart_xdg(){
    if (!settings->value("launch_xdg_autostart", true).toBool())
        return;
    XdgDesktopFileList fileList = XdgAutoStart::desktopFileList();
    foreach (XdgDesktopFile xdgfile, fileList)
        xdgfile.startDetached();
}

void SessionApp::startProcess(QString cmd){
    bool ok;
    if(cmd.contains(" "))
        ok = QProcess::startDetached("/bin/bash", QStringList() << "-c" << cmd);
    else
        ok = QProcess::startDetached(cmd, QStringList());
    if (!ok)
        qWarning() << "Failed to start process:" << cmd;
}
