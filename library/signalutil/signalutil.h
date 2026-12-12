// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FOREST_SIGNALUTIL_H
#define FOREST_SIGNALUTIL_H

#include <QObject>
#include <QSocketNotifier>

#include <csignal>
#include <functional>
#include <initializer_list>
#include <sys/signalfd.h>
#include <unistd.h>

namespace signalutil {

// Blocks the signals in this thread (call before QApplication so every thread inherits the mask).
inline sigset_t block(std::initializer_list<int> signums)
{
    sigset_t mask;
    sigemptyset(&mask);
    for (int signum : signums)
        sigaddset(&mask, signum);
    pthread_sigmask(SIG_BLOCK, &mask, nullptr);
    return mask;
}

// Runs handler on the event loop when a signal in `mask` arrives; delete the result to stop.
inline QObject *watch(const sigset_t &mask, QObject *parent, std::function<void()> handler)
{
    const int fd = signalfd(-1, &mask, SFD_NONBLOCK | SFD_CLOEXEC);
    if (fd < 0)
        return nullptr;
    auto *notifier = new QSocketNotifier(fd, QSocketNotifier::Read, parent);
    QObject::connect(notifier, &QSocketNotifier::activated, notifier, [fd, handler = std::move(handler)] {
        signalfd_siginfo info;
        while (read(fd, &info, sizeof info) == sizeof info) {}
        handler();
    });
    QObject::connect(notifier, &QObject::destroyed, notifier, [fd] { close(fd); });
    return notifier;
}

} // namespace signalutil

#endif // FOREST_SIGNALUTIL_H
