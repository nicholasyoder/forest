// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CAPTURECORE_H
#define CAPTURECORE_H

#include <QImage>
#include <QList>
#include <QRect>
#include <QString>

class QScreen;

namespace capturecore {

struct Options {
    bool save = true;
    bool clipboard = true;
    QString outputFile; // overrides the auto-named path in the Screenshots dir
};

struct Shot {
    QScreen *screen;
    QImage image;
};

// Composites the outputs under `region` (logical coords) at the densest
// scale among them, so fractional-scale captures keep their physical pixels.
QImage crop(const QList<Shot> &shots, const QRect &region);

// crop() over the union of all outputs.
QImage compose(const QList<Shot> &shots);

// Next free Screenshot_YYYY-MM-DD_HH-MM-SS[_N].png in <Pictures>/Screenshots
// (created if missing); empty on failure.
QString autoPath();

// Saves and/or copies per `opts`, then notifies. Returns the process exit code.
int deliver(const QImage &image, const Options &opts);

void notify(const QString &summary, const QString &body, bool failure, const QString &imagePath = {});

// Detached helper (--serve-notify) that posts a saved-screenshot notification
// with an Open action and launches xdg-open if invoked before it closes.
int serveNotify(int argc, char *argv[]);

} // namespace capturecore

#endif // CAPTURECORE_H
