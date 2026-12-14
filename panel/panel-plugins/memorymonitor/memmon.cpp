// SPDX-License-Identifier: LGPL-3.0-or-later

#include "memmon.h"

#include <QFile>
#include <QSettings>

#include "memorymonitorconfig.h"
#include "memorypopup.h"
#include "colorconfig.h"

memmon::memmon(QWidget *parent) : GraphMonitor(QLatin1String(memorymonitorconfig::settings_app), parent) {}

QWidget *memmon::createPopupContent()
{
    popupContent = new MemoryPopup;
    return popupContent;
}

QList<QColor> memmon::loadSeriesSettings(const QSettings &settings)
{
    namespace cfg = memorymonitorconfig;
    const QColor ramcolor = colorconfig::read(settings, cfg::ramcolor,
                                              cfg::ramcolor_default, cfg::ramopacity);
    const QColor swapcolor = colorconfig::read(settings, cfg::swapcolor,
                                               cfg::swapcolor_default, cfg::swapopacity);

    if (popupContent)
        popupContent->setColors(ramcolor, swapcolor, backgroundColor());

    const QString sbehavior = settings.value(cfg::swapbehavior, cfg::swap_combine).toString();
    SwapBehavior next = SwapBehavior::Combine;
    if (sbehavior == cfg::swap_disabled)
        next = SwapBehavior::Disabled;
    else if (sbehavior == cfg::swap_separate)
        next = SwapBehavior::Separate;

    if (next != swapbehavior) {
        swapbehavior = next;
        graph()->clear();
    }

    if (swapbehavior == SwapBehavior::Separate)
        return {ramcolor, swapcolor};
    return {ramcolor};
}

QList<qreal> memmon::sample()
{
    QFile file(QStringLiteral("/proc/meminfo"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};

    // Parsed by key, not line position; values are in kB.
    double memtotal = 0, memfree = 0, swaptotal = 0, swapfree = 0;
    double buffers = 0, cached = 0, sreclaimable = 0;
    // readAll(): atEnd() is true up front for /proc files (reported size 0).
    for (const QByteArray &line : file.readAll().split('\n')) {
        const qsizetype colon = line.indexOf(':');
        if (colon < 0)
            continue;
        const QByteArrayView key = QByteArrayView(line).first(colon);
        const double value = line.mid(colon + 1).trimmed().split(' ').value(0).toDouble();
        if (key == "MemTotal") memtotal = value;
        else if (key == "MemAvailable") memfree = value;
        else if (key == "Buffers") buffers = value;
        else if (key == "Cached") cached = value;
        else if (key == "SReclaimable") sreclaimable = value;
        else if (key == "SwapTotal") swaptotal = value;
        else if (key == "SwapFree") swapfree = value;
    }

    if (popupContent) {
        const MemorySample s{memtotal, memfree, buffers + cached + sreclaimable, swaptotal, swapfree};
        if (popupContent->addSample(s))
            adjustPopupSize();
    }

    auto fraction = [](double total, double free) { return total > 0 ? (total - free) / total : 0.0; };
    switch (swapbehavior) {
    case SwapBehavior::Disabled:
        return {fraction(memtotal, memfree)};
    case SwapBehavior::Combine:
        return {fraction(memtotal + swaptotal, memfree + swapfree)};
    case SwapBehavior::Separate:
        return {fraction(memtotal, memfree), fraction(swaptotal, swapfree)};
    }
    return {};
}
