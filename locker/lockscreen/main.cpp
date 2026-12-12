// SPDX-License-Identifier: LGPL-3.0-or-later

#include <QApplication>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>

#include "flogger.h"
#include "fstyleloader.h"
#include "lockscreen.h"
#include "signalutil.h"

namespace {

// Disable core dumps before QApplication/PAM allocate anything. PR_SET_DUMPABLE is
// dropped later in LockScreen::start() after the Wayland registry roundtrip.
void disableCoreDumps()
{
    const rlimit zero{0, 0};
    if (setrlimit(RLIMIT_CORE, &zero) != 0)
        fprintf(stderr, "lockscreen: setrlimit(RLIMIT_CORE, 0) failed: %s\n", strerror(errno));

    const int fd = open("/proc/self/coredump_filter", O_WRONLY | O_CLOEXEC);
    if (fd >= 0) {
        if (write(fd, "0", 1) != 1)
            fprintf(stderr, "lockscreen: writing /proc/self/coredump_filter failed: %s\n", strerror(errno));
        close(fd);
    } else if (errno != ENOENT) {
        fprintf(stderr, "lockscreen: open(/proc/self/coredump_filter) failed: %s\n", strerror(errno));
    }
}

} // namespace

int main(int argc, char *argv[])
{
    // Never reconnect in-place; die on Wayland disconnect so a fresh locker reclaims the lock.
    qunsetenv("QT_WAYLAND_RECONNECT");
    disableCoreDumps();

    // SIGUSR1 unlocks (as in swaylock).
    const sigset_t unlockMask = signalutil::block({SIGUSR1});

    QApplication app(argc, argv);
    app.setApplicationName("forest-lockscreen");
    app.setQuitOnLastWindowClosed(false);
    FLogger::install("lockscreen");

    fstyleloader::apply("login");

    LockScreen lockScreen;
    if (!lockScreen.start())
        return 1;

    signalutil::watch(unlockMask, &app, [&lockScreen] { lockScreen.unlockAndQuit(); });

    return app.exec();
}
