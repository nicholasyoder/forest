// SPDX-License-Identifier: LGPL-3.0-or-later

#include "greeter.h"
#include "flogger.h"

#include "fstyleloader.h"

#include <QApplication>

int main(int argc, char *argv[]) {
    QApplication a(argc, argv);
    FLogger::install("greeter");
    fstyleloader::apply("login");
    Greeter greeter;
    return a.exec();
}
