// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CPUMON_H
#define CPUMON_H

#include <QHash>

#include "graphmonitor.h"

class CpuPopup;

class cpumon : public GraphMonitor
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "forest.panel.cpumonitor.plugin" FILE "cpumonitor.json")
    Q_INTERFACES(panelpluginterface)

public:
    cpumon();

protected:
    QList<QColor> loadSeriesSettings(const QSettings &settings) override;
    QList<qreal> sample() override;
    QWidget *createPopupContent() override;
    void onPopupAboutToShow() override;

private:
    struct CpuCounters {
        unsigned long long usage = 0;
        unsigned long long total = 0;
    };

    void updatePopupSubtitle();

    CpuCounters prevTotal;
    QHash<int, CpuCounters> prevCores;
    CpuPopup *popupContent = nullptr;
};

#endif // CPUMON_H
