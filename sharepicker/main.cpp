// SPDX-License-Identifier: LGPL-3.0-or-later

#include "flogger.h"
#include "fstyleloader.h"
#include "sharepicker.h"
#include "toplevelcapture.h"

#include <QApplication>
#include <QFile>
#include <QTextStream>
#include <cstdio>
#include <unistd.h>

int main(int argc, char *argv[]) {
    if (isatty(STDIN_FILENO)) {
        QTextStream(stderr) << "forest-share-picker: reads xdg-desktop-portal-wlr dmenu entries on stdin\n";
        return 2;
    }

    QFile in;
    if (!in.open(stdin, QIODevice::ReadOnly))
        return 1;
    const QList<ShareEntry> entries = parseShareEntries(in.readAll());
    if (entries.isEmpty())
        return 0;

    QApplication app(argc, argv);
    FLogger::install("share-picker");
    fstyleloader::applypalette();
    ToplevelCapture::preload();

    SharePicker picker(entries);
    if (picker.exec() != QDialog::Accepted)
        return 0;

    const QString chosen = picker.selectedLine();
    if (!chosen.isEmpty()) {
        QTextStream out(stdout);
        out << chosen << '\n';
        out.flush();
    }
    return 0;
}
