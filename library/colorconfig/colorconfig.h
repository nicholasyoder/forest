// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FOREST_COLORCONFIG_H
#define FOREST_COLORCONFIG_H

#include <QColor>
#include <QString>
#include <QVariant>

class QSettings;

namespace colorconfig {

// Parse #AARRGGBB / #RRGGBB / named color, QColor variant, or legacy "r,g,b".
QColor parse(const QVariant &value, const QColor &fallback = QColor());

// Read a stored color, applying legacy_opacity_key only if the color lacked alpha.
QColor read(const QSettings &settings, const QString &key, const QColor &fallback,
            const QString &legacy_opacity_key = QString());

// Store a color as #AARRGGBB and drop any legacy separate opacity key.
void write(QSettings &settings, const QString &key, const QColor &color,
           const QString &legacy_opacity_key = QString());

} // namespace colorconfig

#endif // FOREST_COLORCONFIG_H
