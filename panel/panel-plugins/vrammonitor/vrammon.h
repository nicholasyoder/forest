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

public:
    explicit vrammon(const QString &instanceId, QWidget *parent = nullptr);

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

class VramMonitorFactory : public QObject, public PanelAppletFactory
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "vrammonitor.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) override
    {
        auto *applet = new vrammon(context.instanceId, parent);
        applet->init(context.panelScale);
        return applet;
    }
};

#endif // VRAMMON_H
