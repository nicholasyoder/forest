// SPDX-License-Identifier: LGPL-3.0-or-later

#include "supervisedprocess.h"
#include "sessionenv.h"

#include <QDebug>
#include <QProcessEnvironment>

#include <csignal>
#include <iterator>
#include <sys/prctl.h>
#include <unistd.h>

SupervisedProcess::SupervisedProcess(const QString &program, int minDelayMs, QObject *parent)
    : QObject(parent), program(program), minDelayMs(minDelayMs)
{
    restartTimer.setSingleShot(true);
    connect(&restartTimer, &QTimer::timeout, this, &SupervisedProcess::start);

    process.setProcessChannelMode(QProcess::ForwardedChannels);
    connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (stopping || (status == QProcess::NormalExit && code == 0))
            return;
        static constexpr int delaysMs[] = {0, 1000, 5000, 30000};
        fastCrashes = uptime.elapsed() < 30000 ? fastCrashes + 1 : 0;
        int delay = qMax(this->minDelayMs, delaysMs[qMin(fastCrashes, int(std::size(delaysMs)) - 1)]);
        qWarning() << this->program << "exited (status" << status << "code" << code << "), restarting in" << delay << "ms";
        restartTimer.start(delay);
    });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            qWarning() << "Failed to start" << this->program;
    });
}

void SupervisedProcess::start()
{
    if (stopping)
        return;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    sessionenv::applyCursorEnv(env);
    process.setProcessEnvironment(env);
    const pid_t parentPid = getpid();
    process.setChildProcessModifier([parentPid] {
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() != parentPid)
            _exit(1);
    });
    uptime.start();
    process.start(program, QStringList());
}

void SupervisedProcess::stop()
{
    stopping = true;
    restartTimer.stop();
    if (process.state() != QProcess::NotRunning)
        process.terminate();
}

void SupervisedProcess::waitForStopped(int msecs)
{
    if (process.state() != QProcess::NotRunning)
        process.waitForFinished(msecs);
}
