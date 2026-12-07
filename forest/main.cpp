// SPDX-License-Identifier: LGPL-3.0-or-later

#include "forest.h"
#include "flogger.h"
#include <QApplication>

#include <optional>

#ifdef __GLIBC__
#include <malloc.h>
#endif

int main(int argc, char *argv[]){
#ifdef __GLIBC__
    // Cap per-thread glibc arenas before Qt/GLib spawn worker threads.
    mallopt(M_ARENA_MAX, 2);
#endif
    // forest holds layer-shell and custom protocol state; exit on Wayland disconnect for
    // forest-session to respawn cleanly, then restore the var for launched user apps.
    const std::optional<QByteArray> reconnectEnv = qEnvironmentVariableIsSet("QT_WAYLAND_RECONNECT")
        ? std::optional<QByteArray>(qgetenv("QT_WAYLAND_RECONNECT"))
        : std::nullopt;
    if (reconnectEnv)
        qunsetenv("QT_WAYLAND_RECONNECT");
    QApplication a(argc, argv);
    if (reconnectEnv)
        qputenv("QT_WAYLAND_RECONNECT", *reconnectEnv);
    // Qt registers this app ID with the host portal, which GlobalShortcuts requires.
    QGuiApplication::setDesktopFileName("org.forest.Forest");
    // Long-lived shell: closing a transient window (confirm card, popup) mustn't quit it.
    a.setQuitOnLastWindowClosed(false);
    FLogger::install("forest");
    forest w;

    w.setup();

    return a.exec();
}
