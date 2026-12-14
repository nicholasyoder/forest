// SPDX-License-Identifier: LGPL-3.0-or-later

#include "cpumon.h"

#include <QFile>
#include <QSettings>

#include "cpumonitorconfig.h"
#include "cpupopup.h"
#include "colorconfig.h"

namespace {

bool parseCpuLine(const QByteArray &line, unsigned long long &usage, unsigned long long &total)
{
    // "cpu[N] user nice system idle iowait irq softirq steal guest guest_nice".
    // guest/guest_nice are already inside user/nice; iowait stays busy to show disk flushes.
    const QList<QByteArray> parts = line.simplified().split(' ');
    if (parts.size() < 5)
        return false;

    total = 0;
    unsigned long long idle = 0;
    for (int c = 1; c < qMin(int(parts.size()), 9); ++c) {
        const unsigned long long v = parts[c].toULongLong();
        total += v;
        if (c == 4)
            idle = v;
    }
    usage = total - idle;
    return true;
}

QString readLoadAverage()
{
    QFile file(QStringLiteral("/proc/loadavg"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    const QList<QByteArray> parts = file.readLine().simplified().split(' ');
    if (parts.size() < 3)
        return {};
    return QStringLiteral("Load %1 · %2 · %3")
        .arg(QString::fromLatin1(parts[0]), QString::fromLatin1(parts[1]), QString::fromLatin1(parts[2]));
}

QString readAverageFrequency(const QList<int> &coreIds)
{
    double sumKHz = 0.0;
    int count = 0;
    for (int id : coreIds) {
        QFile file(QStringLiteral("/sys/devices/system/cpu/cpu%1/cpufreq/scaling_cur_freq").arg(id));
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        bool ok = false;
        const double khz = file.readLine().trimmed().toDouble(&ok);
        if (ok && khz > 0.0) {
            sumKHz += khz;
            ++count;
        }
    }
    if (count == 0)
        return {};
    const double avgMHz = (sumKHz / count) / 1000.0;
    if (avgMHz >= 1000.0)
        return QStringLiteral("%1 GHz").arg(avgMHz / 1000.0, 0, 'f', 2);
    return QStringLiteral("%1 MHz").arg(qRound(avgMHz));
}

} // namespace

cpumon::cpumon(QWidget *parent) : GraphMonitor(QLatin1String(cpumonitorconfig::settings_app), parent) {}

QWidget *cpumon::createPopupContent()
{
    popupContent = new CpuPopup;
    return popupContent;
}

void cpumon::onPopupAboutToShow()
{
    updatePopupSubtitle();
}

QList<QColor> cpumon::loadSeriesSettings(const QSettings &settings)
{
    namespace cfg = cpumonitorconfig;
    const QColor fg = colorconfig::read(settings, cfg::foregroundcolor,
                                             cfg::foregroundcolor_default, cfg::foregroundopacity);
    if (popupContent)
        popupContent->setColors(fg, backgroundColor());
    return {fg};
}

QList<qreal> cpumon::sample()
{
    QFile file(QStringLiteral("/proc/stat"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};

    bool hasTotal = false;
    qreal totalFrac = 0.0;
    QList<int> coreIds;
    QList<QPair<int, qreal>> coreSamples;

    for (const QByteArray &line : file.readAll().split('\n')) {
        if (!line.startsWith("cpu"))
            break;

        unsigned long long usage = 0, total = 0;
        if (line.startsWith("cpu ")) {
            if (!parseCpuLine(line, usage, total))
                continue;
            if (prevTotal.total > 0 && total > prevTotal.total) {
                totalFrac = double(usage - prevTotal.usage) / double(total - prevTotal.total);
                hasTotal = true;
            }
            prevTotal = {usage, total};
        } else {
            const qsizetype space = line.indexOf(' ');
            if (space <= 3)
                continue;
            bool ok = false;
            const int coreId = line.mid(3, space - 3).toInt(&ok);
            if (!ok || !parseCpuLine(line, usage, total))
                continue;
            coreIds.append(coreId);
            const CpuCounters prev = prevCores.value(coreId);
            if (prev.total > 0 && total > prev.total) {
                const qreal frac = double(usage - prev.usage) / double(total - prev.total);
                coreSamples.append({coreId, frac});
            }
            prevCores.insert(coreId, {usage, total});
        }
    }

    if (popupContent) {
        if (popupContent->ensureCores(coreIds))
            adjustPopupSize();
        if (hasTotal)
            popupContent->addSample(totalFrac, coreSamples);
        if (isPopupVisible())
            updatePopupSubtitle();
    }

    if (!hasTotal)
        return {};
    return {totalFrac};
}

void cpumon::updatePopupSubtitle()
{
    if (!popupContent)
        return;
    QStringList parts;
    const QString load = readLoadAverage();
    if (!load.isEmpty())
        parts.append(load);
    const QString freq = readAverageFrequency(prevCores.keys());
    if (!freq.isEmpty())
        parts.append(freq);
    popupContent->setSubtitle(parts.join(QStringLiteral("  ·  ")));
}
