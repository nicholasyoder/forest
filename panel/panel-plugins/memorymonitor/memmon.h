// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MEMMON_H
#define MEMMON_H

#include "graphmonitor.h"

class memmon : public GraphMonitor
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "forest.panel.memorymonitor.plugin" FILE "memorymonitor.json")
    Q_INTERFACES(panelpluginterface)

public:
    memmon();

protected:
    QList<QColor> loadSeriesSettings(const QSettings &settings) override;
    QList<qreal> sample() override;

private:
    enum class SwapBehavior { Disabled, Combine, Separate };
    SwapBehavior swapbehavior = SwapBehavior::Combine;
};

#endif // MEMMON_H
