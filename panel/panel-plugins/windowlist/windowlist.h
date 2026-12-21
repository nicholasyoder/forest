// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef WINDOWLIST_H
#define WINDOWLIST_H

#include <QHBoxLayout>
#include <QMap>
#include <QWidget>

#include "imagepopup.h"
#include "panelpluginterface.h"
#include "topleveltracker.h"
#include "windowbutton.h"

class windowlist : public QWidget, public PanelApplet {
    Q_OBJECT

public:
    explicit windowlist(const PanelAppletContext &context, QWidget *parent = nullptr);
    ~windowlist() override;

    QWidget *widget() override { return this; }
    void reloadSettings() override;

signals:
    void updatebuttondata();

private slots:
    void loadsettings();

    void onWindowAdded(ForeignToplevelHandle *handle);
    void onWindowRemoved(ForeignToplevelHandle *handle);
    void onWindowChanged(ForeignToplevelHandle *handle);

    void onButtonMoved(windowbutton *wbt, bool left);

    void refreshVisibility();

private:
    QHBoxLayout *mainlayout = new QHBoxLayout();
    QMap<ForeignToplevelHandle*, windowbutton*> button_list;

    ToplevelTracker *tracker = nullptr; // host-owned
    AppIndex *apps = nullptr;           // host-owned
    int maxbtsize = 0;
    imagepopup *ipopup = nullptr;
};

class WindowListFactory : public QObject, public PanelAppletFactory {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "windowlist.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) override {
        return new windowlist(context, parent);
    }
};

#endif // WINDOWLIST_H
