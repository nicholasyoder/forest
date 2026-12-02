// SPDX-License-Identifier: LGPL-3.0-or-later

#include "cpumon.h"

#include <QFile>
#include <QSettings>

#include "cpumonitorconfig.h"
#include "miscutills.h"

cpumon::cpumon() : GraphMonitor(QLatin1String(cpumonitorconfig::settings_app)) {}

QList<QColor> cpumon::loadSeriesSettings(const QSettings &settings)
{
    namespace cfg = cpumonitorconfig;
    return {miscutills::read_color(settings, cfg::foregroundcolor,
                                   cfg::foregroundcolor_default, cfg::foregroundopacity)};
}

QList<qreal> cpumon::sample()
{
    QFile file(QStringLiteral("/proc/stat"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};

    // "cpu user nice system idle iowait irq softirq steal guest guest_nice".
    // guest/guest_nice are already inside user/nice; iowait stays busy to show disk flushes.
    const QStringList sections = QString::fromLatin1(file.readLine()).split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (sections.size() < 5)
        return {};

    unsigned long long total = 0, idle = 0;
    for (int c = 1; c < qMin(int(sections.size()), 9); ++c) {
        const unsigned long long v = sections[c].toULongLong();
        total += v;
        if (c == 4)
            idle = v;
    }
    const unsigned long long usage = total - idle;

    QList<qreal> result;
    if (total > oldtotal)
        result.append(double(usage - oldvalue) / double(total - oldtotal));

    oldvalue = usage;
    oldtotal = total;
    return result;
}
