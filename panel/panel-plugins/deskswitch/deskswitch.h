// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef DESKSWITCH_H
#define DESKSWITCH_H

#include <QBoxLayout>

#include "deskbutton.h"
#include "panelbutton.h"
#include "panelpluginterface.h"
#include "topleveltracker.h"
#include "workspacetracker.h"

class deskswitch : public panelbutton, public PanelApplet {
    Q_OBJECT

public:
    explicit deskswitch(const PanelAppletContext &context, QWidget *parent = nullptr);
    ~deskswitch() override = default;

    QWidget *widget() override { return this; }
    void onPanelEdgeChanged(Qt::Edge edge, Qt::Orientation orientation) override;
    void onPanelScaleChanged(qreal scale) override;

signals:
    void activate(int desk);

private slots:
    void setupbts();
    void switchtodesk(int index);
    void onWorkspacesChanged();

private:
    QBoxLayout *baselayout = nullptr;
    QList<deskbutton*> dbuttons;
    WorkspaceTracker *workspaces = nullptr; // host-owned
    qreal panelScale = 1.0;
};

class DeskSwitchFactory : public QObject, public PanelAppletFactory {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "deskswitch.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) override {
        return new deskswitch(context, parent);
    }
};

#endif // DESKSWITCH_H
