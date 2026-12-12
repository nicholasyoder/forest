// SPDX-License-Identifier: LGPL-3.0-or-later

#include "colorconfig.h"

#include <QSettings>
#include <QStringList>

namespace colorconfig {

QColor parse(const QVariant &value, const QColor &fallback)
{
    if (!value.isValid() || value.isNull())
        return fallback;
    if (value.typeId() == QMetaType::QColor) {
        const QColor c = value.value<QColor>();
        return c.isValid() ? c : fallback;
    }

    QStringList parts;
    if (value.typeId() == QMetaType::QStringList) {
        parts = value.toStringList();
    } else {
        const QString text = value.toString().trimmed();
        if (text.isEmpty())
            return fallback;
        if (const QColor c = QColor::fromString(text); c.isValid())
            return c;
        parts = text.split(QLatin1Char(','));
    }

    if (parts.size() == 3 || parts.size() == 4) {
        int ch[4] = {0, 0, 0, 255};
        for (int i = 0; i < parts.size(); ++i) {
            bool ok = false;
            ch[i] = parts[i].trimmed().toInt(&ok);
            if (!ok || ch[i] < 0 || ch[i] > 255)
                return fallback;
        }
        return QColor(ch[0], ch[1], ch[2], ch[3]);
    }
    return fallback;
}

QColor read(const QSettings &settings, const QString &key, const QColor &fallback,
            const QString &legacy_opacity_key)
{
    const QVariant raw = settings.value(key);
    QColor color = parse(raw, fallback);
    if (!legacy_opacity_key.isEmpty() && settings.contains(legacy_opacity_key)) {
        const QString text = raw.typeId() == QMetaType::QString ? raw.toString().trimmed() : QString();
        const bool has_alpha = raw.typeId() == QMetaType::QColor
            || (text.startsWith(QLatin1Char('#')) && (text.size() == 5 || text.size() == 9));
        if (!has_alpha) {
            bool ok = false;
            const double opacity = settings.value(legacy_opacity_key).toDouble(&ok);
            if (ok)
                color.setAlphaF(qBound(0.0, opacity, 1.0));
        }
    }
    return color;
}

void write(QSettings &settings, const QString &key, const QColor &color,
           const QString &legacy_opacity_key)
{
    settings.setValue(key, color.name(QColor::HexArgb));
    if (!legacy_opacity_key.isEmpty())
        settings.remove(legacy_opacity_key);
}

} // namespace colorconfig
