// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARFACTORY_H
#define TASKBARFACTORY_H

#include "panelpluginterface.h"
#include "taskbarmodel.h"

#include <QObject>
#include <QPointer>

class TaskbarFactory : public QObject, public PanelAppletFactory
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "taskbar.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) override;

private:
    // Outlives the applets, so a panel reload keeps the window order and MRU,
    // but not the host's tracker or app index.
    QPointer<TaskbarModel> m_model;
};

#endif // TASKBARFACTORY_H
