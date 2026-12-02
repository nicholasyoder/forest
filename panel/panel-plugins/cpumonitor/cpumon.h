// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CPUMON_H
#define CPUMON_H

#include "graphmonitor.h"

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

private:
    unsigned long long oldvalue = 0;
    unsigned long long oldtotal = 0;
};

#endif // CPUMON_H
