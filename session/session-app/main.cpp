// SPDX-License-Identifier: LGPL-3.0-or-later

#include "sessionapp.h"
#include "flogger.h"

#include <QCoreApplication>
#include <QSocketNotifier>

#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>

namespace {

int signalPipe[2] = {-1, -1};

void onTermSignal(int)
{
    const int saved = errno;
    const char b = 0;
    (void)!write(signalPipe[1], &b, 1);
    errno = saved;
}

// Self-pipe rather than signalfd: children launched via XdgDesktopFile::startDetached()
// would otherwise inherit blocked SIGTERM/SIGINT masks.
void installSignalHandlers(QCoreApplication &app)
{
    if (pipe2(signalPipe, O_CLOEXEC | O_NONBLOCK) != 0)
        return;

    auto *notifier = new QSocketNotifier(signalPipe[0], QSocketNotifier::Read, &app);
    QObject::connect(notifier, &QSocketNotifier::activated, &app, [&app] {
        char buf[16];
        while (read(signalPipe[0], buf, sizeof(buf)) > 0) {}
        app.quit();
    });

    struct sigaction sa{};
    sa.sa_handler = onTermSignal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGHUP, &sa, nullptr);
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication a(argc, argv);
    FLogger::install("session");
    installSignalHandlers(a);

    SessionApp w;
    w.startSession();
    const int rc = a.exec();
    w.stopSession();
    return rc;
}
