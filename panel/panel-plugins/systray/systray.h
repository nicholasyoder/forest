// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SYSTRAY_H
#define SYSTRAY_H

#include <QHash>
#include <QHBoxLayout>
#include <QWidget>

#include "panelpluginterface.h"

class trayicon;

// StatusNotifierHost: renders the items registered with services-app's watcher.
class systray : public QWidget, public PanelApplet
{
    Q_OBJECT

public:
    explicit systray(QWidget *parent = nullptr);
    ~systray() override;

    QWidget *widget() override { return this; }

private:
    void registerHost();

private slots:
    // identifier is the StatusNotifierWatcher's "busName+path" string (see
    // services/services-app/systemtray/statusnotifierwatcher.h).
    void addItem(const QString &identifier);
    void removeItem(const QString &identifier);

private:
    QHBoxLayout *mainLayout = nullptr;
    QHash<QString, trayicon*> tIcons;
    // registerHost() runs at setup and again when the watcher appears.
    bool hostRegistered = false;
};

class SystrayFactory : public QObject, public PanelAppletFactory
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "systray.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &, QWidget *parent = nullptr) override {
        return new systray(parent);
    }
};

#endif // SYSTRAY_H
