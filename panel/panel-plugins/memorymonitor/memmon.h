// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MEMMON_H
#define MEMMON_H

#include "graphmonitor.h"

class MemoryPopup;

class memmon : public GraphMonitor
{
    Q_OBJECT

public:
    explicit memmon(const QString &instanceId, QWidget *parent = nullptr);

protected:
    QList<QColor> loadSeriesSettings(const QSettings &settings) override;
    QList<qreal> sample() override;
    QWidget *createPopupContent() override;

private:
    enum class SwapBehavior { Disabled, Combine, Separate };
    SwapBehavior swapbehavior = SwapBehavior::Combine;
    MemoryPopup *popupContent = nullptr;
};

class MemoryMonitorFactory : public QObject, public PanelAppletFactory
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "memorymonitor.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) override
    {
        auto *applet = new memmon(context.instanceId, parent);
        applet->init(context.panelScale);
        return applet;
    }
};

#endif // MEMMON_H
