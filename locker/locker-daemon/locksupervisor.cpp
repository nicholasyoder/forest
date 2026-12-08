// SPDX-License-Identifier: LGPL-3.0-or-later

#include "locksupervisor.h"
#include "sessionenv.h"

#include <QDebug>
#include <QFile>
#include <QProcessEnvironment>
#include <QStandardPaths>

#include <csignal>
#include <iterator>
#include <sys/prctl.h>
#include <unistd.h>

namespace {

constexpr int kRespawnDelaysMs[] = {0, 1000, 5000};

// Survives a forest-locker crash so the restarted daemon knows to relock.
QString markerPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + "/forest-locker.locked";
}

} // namespace

LockSupervisor::LockSupervisor(QObject *parent)
    : QObject(parent)
{
    m_respawnTimer.setSingleShot(true);
    connect(&m_respawnTimer, &QTimer::timeout, this, &LockSupervisor::spawn);
}

void LockSupervisor::restore()
{
    QFile marker(markerPath());
    if (!marker.open(QIODevice::ReadOnly))
        return;
    // The runtime dir can outlive a session (lingering, another login): only relock our own.
    if (marker.readAll() != qgetenv("XDG_SESSION_ID")) {
        marker.remove();
        return;
    }
    qInfo() << "Previous forest-locker exited while locked: relocking";
    m_requested = true; // the compositor may still hold the abandoned lock
    lock();
}

void LockSupervisor::lock()
{
    m_unlockPending = false;
    if (m_state == Unlocking) {
        m_relockPending = true;
        return;
    }
    if (m_state != Unlocked)
        return;
    setState(Locking);
    spawn();
}

void LockSupervisor::unlock()
{
    if (m_state == Unlocked || m_state == Unlocking)
        return;
    m_relockPending = false;
    // Only this process's own `locked` counts: a respawned one may not hold the lock yet,
    // and SIGUSR1 would kill it before main() blocks the signal.
    if (m_processLocked && m_process && m_process->state() == QProcess::Running)
        sendUnlock();
    else
        m_unlockPending = true;
}

void LockSupervisor::sendUnlock()
{
    kill(m_process->processId(), SIGUSR1);
    setState(Unlocking);
}

void LockSupervisor::spawn()
{
    m_processLocked = false;
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.remove(QStringLiteral("QT_WAYLAND_RECONNECT"));
    sessionenv::applyCursorEnv(env);
    m_process->setProcessEnvironment(env);
    const pid_t parentPid = getpid();
    m_process->setChildProcessModifier([parentPid] {
        // Undo forest-locker's blocked signals; die with forest-locker so its replacement can relock.
        sigset_t mask;
        sigemptyset(&mask);
        pthread_sigmask(SIG_SETMASK, &mask, nullptr);
        prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (getppid() != parentPid)
            _exit(1);
    });
    connect(m_process, &QProcess::readyReadStandardOutput, this, &LockSupervisor::readOutput);
    connect(m_process, &QProcess::finished, this, &LockSupervisor::finished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        qWarning() << "Failed to start forest-lockscreen:" << m_process->errorString();
        m_process->deleteLater();
        m_process = nullptr;
        fail();
    });
    m_process->start("forest-lockscreen");
}

void LockSupervisor::readOutput()
{
    while (m_process->canReadLine()) {
        const QByteArray line = m_process->readLine().trimmed();
        if (line == "locking") {
            m_requested = true;
            continue;
        }
        if (line != "locked")
            continue;
        m_processLocked = true;
        setState(Locked);
        if (m_unlockPending) {
            m_unlockPending = false;
            sendUnlock();
        }
    }
}

void LockSupervisor::finished(int exitCode, QProcess::ExitStatus status)
{
    m_process->deleteLater();
    m_process = nullptr;

    if (status == QProcess::NormalExit && exitCode == 0) {
        m_crashes = 0;
        m_unlockPending = false;
        m_requested = false;
        if (m_relockPending) {
            // A lock arrived while unlocking: go straight to Locking, no Unlocked in between.
            m_relockPending = false;
            setState(Locking);
            spawn();
            return;
        }
        setState(Unlocked);
        return;
    }
    if (status == QProcess::NormalExit && exitCode == 1) {
        qWarning() << "forest-lockscreen could not take the session lock";
        fail();
        return;
    }

    // Request never reached the compositor: the session is still open, so give up.
    // Otherwise keep trying: the compositor holds the abandoned lock until a lockscreen unlocks it.
    const int attempts = int(std::size(kRespawnDelaysMs));
    if (m_state == Locking && !m_requested && m_crashes >= attempts) {
        qWarning() << "forest-lockscreen died" << attempts + 1 << "times without locking, giving up";
        fail();
        return;
    }
    int delay = kRespawnDelaysMs[qMin(m_crashes, attempts - 1)];
    ++m_crashes;
    qWarning() << "forest-lockscreen died (status" << status << "code" << exitCode << "), respawning in" << delay << "ms";
    m_respawnTimer.start(delay);
}

void LockSupervisor::fail()
{
    m_crashes = 0;
    m_unlockPending = false;
    m_relockPending = false;
    m_requested = false;
    setState(Unlocked);
    emit lockFailed();
}

void LockSupervisor::setState(State state)
{
    if (state == m_state)
        return;
    m_state = state;
    if (state == Unlocked) {
        QFile::remove(markerPath());
    } else {
        QFile marker(markerPath());
        if (marker.open(QIODevice::WriteOnly))
            marker.write(qgetenv("XDG_SESSION_ID"));
    }
    emit stateChanged(state);
}
