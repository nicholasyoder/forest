// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef VRAMMON_H
#define VRAMMON_H

#include <QString>
#include <optional>

#include "gpumetrics.h"
#include "graphmonitor.h"

class VramPopup;

class vrammon : public GraphMonitor
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "forest.panel.vrammonitor.plugin" FILE "vrammonitor.json")
    Q_INTERFACES(panelpluginterface)

public:
    vrammon();

protected:
    QList<QColor> loadSeriesSettings(const QSettings &settings) override;
    QList<qreal> sample() override;
    QWidget *createPopupContent() override;
    void onPopupAboutToShow() override;

private:
    gpumetrics::GpuProbe probe;
    QString configuredDeviceId;
    QString resolvedDeviceId;
    std::optional<gpumetrics::GpuDevice> activeDevice;
    VramPopup *popupContent = nullptr;
};

#endif // VRAMMON_H
