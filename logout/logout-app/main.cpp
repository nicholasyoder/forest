// SPDX-License-Identifier: LGPL-3.0-or-later

#include "logout.h"
#include "flogger.h"

#include "../../library/fstyleloader/fstyleloader.h"

int main(int argc, char *argv[]){
    qunsetenv("QT_WAYLAND_RECONNECT");
    QApplication a(argc, argv);
    a.setQuitOnLastWindowClosed(false); // quit explicitly, after the compositor's fade-out
    FLogger::install("logout");
    fstyleloader::apply("logout");
    logoutmanager w;
    w.show();
    w.set_initial_focus();
    return a.exec();
}
