// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GPUMON_H
#define GPUMON_H

#include <QString>
#include <optional>

#include "gpumetrics.h"
#include "graphmonitor.h"

class GpuPopup;

class gpumon : public GraphMonitor
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "forest.panel.gpumonitor.plugin" FILE "gpumonitor.json")
    Q_INTERFACES(panelpluginterface)

public:
    gpumon();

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
    GpuPopup *popupContent = nullptr;
};

#endif // GPUMON_H
