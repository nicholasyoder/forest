// SPDX-License-Identifier: LGPL-3.0-or-later

#include "crashrecovery.h"
#include "crashincident.h"
#include "../notifications/notify.h"

#include <QApplication>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>
#include <QDebug>
#include <QDir>
#include <QDynamicPropertyChangeEvent>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <unistd.h>

namespace {

constexpr char kStartupProperty[] = "forestStartupOverlay";
constexpr int kWatchDebounceMs = 250;

const QString kLoginService = QStringLiteral("org.freedesktop.login1");
const QString kLoginManagerPath = QStringLiteral("/org/freedesktop/login1");
const QString kLoginManagerIface = QStringLiteral("org.freedesktop.login1.Manager");
const QString kLoginSessionIface = QStringLiteral("org.freedesktop.login1.Session");
const QString kDBusPropsIface = QStringLiteral("org.freedesktop.DBus.Properties");
const QString kScreenSaverService = QStringLiteral("org.freedesktop.ScreenSaver");
const QString kScreenSaverPath = QStringLiteral("/org/freedesktop/ScreenSaver");

} // namespace

CrashRecovery::CrashRecovery(notify *notifier, QObject *parent)
    : QObject(parent)
    , m_notify(notifier)
{
    m_checkTimer.setSingleShot(true);
    m_checkTimer.setInterval(kWatchDebounceMs);
    connect(&m_checkTimer, &QTimer::timeout, this, &CrashRecovery::tryClaimAndNotify);
}

void CrashRecovery::setup()
{
    m_runtimeDir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    m_waylandDisplay = qEnvironmentVariable("WAYLAND_DISPLAY");
    m_sessionId = qgetenv("XDG_SESSION_ID");

    if (m_notify) {
        connect(m_notify, &notify::ActivationToken, this, &CrashRecovery::onActivationToken);
        connect(m_notify, &notify::ActionInvoked, this, &CrashRecovery::onActionInvoked);
        connect(m_notify, &notify::NotificationClosed, this, &CrashRecovery::onNotificationClosed);
    }

    m_startupHeld = qApp && qApp->property(kStartupProperty).toBool();
    if (m_startupHeld)
        qApp->installEventFilter(this);

    if (!m_runtimeDir.isEmpty()) {
        m_runtimeWatcher.addPath(m_runtimeDir);
        connect(&m_runtimeWatcher, &QFileSystemWatcher::directoryChanged, this, &CrashRecovery::scheduleCheck);
    }

    queryLogindState();
    queryScreenSaverState();
}

bool CrashRecovery::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == qApp && event->type() == QEvent::DynamicPropertyChange
        && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == kStartupProperty
        && !qApp->property(kStartupProperty).toBool()) {
        m_startupHeld = false;
        qApp->removeEventFilter(this);
        scheduleCheck();
    }
    return QObject::eventFilter(watched, event);
}

void CrashRecovery::queryLogindState()
{
    QDBusConnection sys = QDBusConnection::systemBus();
    if (!sys.isConnected()) {
        m_logindChecked = true;
        scheduleCheck();
        return;
    }

    QDBusMessage call = m_sessionId.isEmpty()
        ? (QDBusMessage::createMethodCall(kLoginService, kLoginManagerPath, kLoginManagerIface, QStringLiteral("GetSessionByPID"))
           << uint(getpid()))
        : (QDBusMessage::createMethodCall(kLoginService, kLoginManagerPath, kLoginManagerIface, QStringLiteral("GetSession"))
           << QString::fromLocal8Bit(m_sessionId));

    auto *watcher = new QDBusPendingCallWatcher(sys.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QDBusObjectPath> reply = *w;
        w->deleteLater();
        if (!reply.isValid()) {
            m_logindChecked = true;
            scheduleCheck();
            return;
        }

        m_logindSessionPath = reply.value().path();
        QDBusConnection bus = QDBusConnection::systemBus();
        bus.connect(kLoginService, m_logindSessionPath, kDBusPropsIface,
                    QStringLiteral("PropertiesChanged"), this,
                    SLOT(onLogindPropertiesChanged(QString, QVariantMap, QStringList)));
        bus.connect(kLoginService, m_logindSessionPath, kLoginSessionIface,
                    QStringLiteral("Unlock"), this, SLOT(onLogindUnlock()));

        QDBusMessage getProp = QDBusMessage::createMethodCall(
            kLoginService, m_logindSessionPath, kDBusPropsIface, QStringLiteral("Get"));
        getProp << kLoginSessionIface << QStringLiteral("LockedHint");
        auto *propWatcher = new QDBusPendingCallWatcher(bus.asyncCall(getProp), this);
        connect(propWatcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *pw) {
            QDBusPendingReply<QDBusVariant> propReply = *pw;
            pw->deleteLater();
            if (propReply.isValid())
                m_logindLocked = propReply.value().variant().toBool();
            m_logindChecked = true;
            scheduleCheck();
        });
    });
}

void CrashRecovery::queryScreenSaverState()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        m_screenSaverChecked = true;
        scheduleCheck();
        return;
    }

    bus.connect(kScreenSaverService, QString(), kScreenSaverService,
                QStringLiteral("ActiveChanged"), this, SLOT(onScreenSaverActiveChanged(bool)));

    QDBusMessage call = QDBusMessage::createMethodCall(
        kScreenSaverService, kScreenSaverPath, kScreenSaverService, QStringLiteral("GetActive"));
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<bool> reply = *w;
        w->deleteLater();
        if (reply.isValid())
            m_screenSaverLocked = reply.value();
        m_screenSaverChecked = true;
        scheduleCheck();
    });
}

void CrashRecovery::onLogindPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &)
{
    if (interface != kLoginSessionIface)
        return;
    const auto it = changed.constFind(QStringLiteral("LockedHint"));
    if (it == changed.constEnd())
        return;
    m_logindLocked = it->toBool();
    if (!m_logindLocked)
        scheduleCheck();
}

void CrashRecovery::onLogindUnlock()
{
    scheduleCheck();
}

void CrashRecovery::onScreenSaverActiveChanged(bool active)
{
    m_screenSaverLocked = active;
    if (!active)
        scheduleCheck();
}

void CrashRecovery::scheduleCheck()
{
    if (!m_logindChecked || !m_screenSaverChecked || m_startupHeld)
        return;
    m_checkTimer.start();
}

bool CrashRecovery::isSessionLocked() const
{
    if (!m_logindChecked || !m_screenSaverChecked || m_startupHeld)
        return true;
    if (m_logindLocked || m_screenSaverLocked)
        return true;
    return crashincident::isLockerMarkerActive(m_runtimeDir, m_sessionId);
}

void CrashRecovery::tryClaimAndNotify()
{
    if (!m_notify || m_runtimeDir.isEmpty() || isSessionLocked())
        return;

    crashincident::CrashIncident incident;
    const crashincident::ClaimResult res = crashincident::claimIncident(m_runtimeDir, m_waylandDisplay, incident);
    if (res == crashincident::ClaimResult::Invalid) {
        qWarning() << "CrashRecovery: ignored invalid or untrusted crash incident marker";
        return;
    }
    if (res != crashincident::ClaimResult::Claimed)
        return;

    qWarning() << "CrashRecovery: claimed Biome crash incident"
               << "(count" << incident.count << "signal" << incident.signal
               << "exit_status" << incident.exitStatus << "display" << incident.display << ")";

    QVariantMap hints;
    hints.insert(QStringLiteral("urgency"), QVariant::fromValue<uchar>(1));
    hints.insert(QStringLiteral("category"), QStringLiteral("x-forest.crash-recovery"));

    const QStringList actions = {
        QStringLiteral("open-logs"), QStringLiteral("View Logs"),
        QStringLiteral("create-report"), QStringLiteral("Create Report"),
    };

    m_crashNotifId = m_notify->show_notification(
        QStringLiteral("Forest"),
        m_crashNotifId,
        QStringLiteral("dialog-warning"),
        crashincident::formatSummary(incident),
        crashincident::formatBody(incident),
        actions,
        hints,
        0);
}

void CrashRecovery::onActivationToken(uint id, const QString &token)
{
    if (id != 0 && (id == m_crashNotifId || id == m_reportNotifId))
        m_activationTokens.insert(id, token);
}

void CrashRecovery::onActionInvoked(uint id, const QString &actionKey)
{
    const QString token = m_activationTokens.take(id);
    if (id != 0 && id == m_crashNotifId) {
        if (actionKey == QLatin1String("open-logs"))
            openLogs(token);
        else if (actionKey == QLatin1String("create-report"))
            createReport();
    } else if (id != 0 && id == m_reportNotifId) {
        if (actionKey == QLatin1String("open-report-dir") && !m_lastReportDir.isEmpty())
            openWithToken(m_lastReportDir, token);
    }
}

void CrashRecovery::onNotificationClosed(uint id, uint)
{
    m_activationTokens.remove(id);
    if (id == m_crashNotifId)
        m_crashNotifId = 0;
    else if (id == m_reportNotifId)
        m_reportNotifId = 0;
}

void CrashRecovery::openLogs(const QString &token)
{
    const QString logsDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/forest/logs");
    openWithToken(QDir(logsDir).exists() ? logsDir : QDir::homePath(), token);
}

void CrashRecovery::createReport()
{
    if (m_reportProc)
        return;

    const QString exe = QStandardPaths::findExecutable(QStringLiteral("forest-report"));
    if (exe.isEmpty()) {
        if (m_notify) {
            m_reportNotifId = m_notify->show_notification(
                QStringLiteral("Forest"), m_reportNotifId, QStringLiteral("dialog-error"),
                QStringLiteral("Diagnostic report failed"),
                QStringLiteral("Could not find 'forest-report' in PATH."),
                {}, {}, 0);
        }
        return;
    }

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString dest = QDir::home().filePath(QStringLiteral("forest-report-%1.zip").arg(stamp));

    auto *proc = new QProcess(this);
    m_reportProc = proc;
    proc->setProcessChannelMode(QProcess::MergedChannels);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, proc, dest](int exitCode, QProcess::ExitStatus status) {
        if (m_reportProc == proc)
            m_reportProc = nullptr;
        const QString output = QString::fromUtf8(proc->readAllStandardOutput()).trimmed();
        proc->deleteLater();
        if (!m_notify)
            return;

        if (status == QProcess::NormalExit && exitCode == 0) {
            const QString savedPath = output.isEmpty() ? dest : output.section(QLatin1Char('\n'), 0, 0);
            m_lastReportDir = QFileInfo(savedPath).absolutePath();
            m_reportNotifId = m_notify->show_notification(
                QStringLiteral("Forest"),
                m_reportNotifId,
                QStringLiteral("document-save"),
                QStringLiteral("Diagnostic report saved"),
                QStringLiteral("Saved redacted diagnostic bundle to %1").arg(savedPath),
                {QStringLiteral("open-report-dir"), QStringLiteral("Open Folder")},
                {},
                0);
        } else {
            m_reportNotifId = m_notify->show_notification(
                QStringLiteral("Forest"),
                m_reportNotifId,
                QStringLiteral("dialog-error"),
                QStringLiteral("Diagnostic report failed"),
                output.isEmpty()
                    ? QStringLiteral("forest-report exited with status %1.").arg(exitCode)
                    : output,
                {},
                {},
                0);
        }
    });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart)
            return;
        if (m_reportProc == proc)
            m_reportProc = nullptr;
        const QString msg = proc->errorString();
        proc->deleteLater();
        if (m_notify) {
            m_reportNotifId = m_notify->show_notification(
                QStringLiteral("Forest"),
                m_reportNotifId,
                QStringLiteral("dialog-error"),
                QStringLiteral("Diagnostic report failed"),
                msg,
                {},
                {},
                0);
        }
    });

    proc->start(exe, {QStringLiteral("-o"), dest});
}

void CrashRecovery::openWithToken(const QString &target, const QString &token)
{
    QProcess proc;
    proc.setProgram(QStringLiteral("xdg-open"));
    proc.setArguments({target});
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (token.isEmpty())
        env.remove(QStringLiteral("XDG_ACTIVATION_TOKEN"));
    else
        env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), token);
    proc.setProcessEnvironment(env);
    if (!proc.startDetached())
        qWarning() << "CrashRecovery: failed to launch xdg-open for" << target;
}
