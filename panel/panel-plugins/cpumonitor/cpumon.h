// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CPUMON_H
#define CPUMON_H

#include <QHash>

#include "graphmonitor.h"

class CpuPopup;

class cpumon : public GraphMonitor
{
    Q_OBJECT

public:
    explicit cpumon(const QString &instanceId, QWidget *parent = nullptr);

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

class CpuMonitorFactory : public QObject, public PanelAppletFactory
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "cpumonitor.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) override
    {
        auto *applet = new cpumon(context.instanceId, parent);
        applet->init(context.panelScale);
        return applet;
    }
};

#endif // CPUMON_H
