// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANEL_H
#define PANEL_H

#include <QBoxLayout>
#include <QFrame>
#include <QList>
#include <QMenu>
#include <QSettings>
#include <QtDBus>

#include "app_plugin_interface.h"
#include "panelpluginterface.h"
#include "autohidemanager.h"
#include "geometrymanager.h"

class AppIndex;
class ToplevelTracker;

class panelQFrame : public QFrame
{
    Q_OBJECT

public:
    panelQFrame(){}

signals:
    void resized();

protected:
    void resizeEvent(QResizeEvent*){emit resized();}
};

class panel : public QWidget, app_plugin_interface
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.panel")
    Q_PLUGIN_METADATA(IID FOREST_APP_PLUGIN_IID)
    Q_INTERFACES(app_plugin_interface)

public:
    panel();
    ~panel();

    //begin pluginterface
    void setupPlug() override;
    //end pluginterface

public slots:
    Q_SCRIPTABLE void reloadsettings(){settings->sync(); loadsettings();}
    Q_SCRIPTABLE void reloadplugins();
    // settings_path is the applet's "settings" metadata, e.g. "desktop/panel/clock".
    Q_SCRIPTABLE void reloadappletsettings(const QString &settings_path);

protected:
    void mouseReleaseEvent(QMouseEvent *event) override;

private slots:
    void showsettings();
    void update_panel_size();

private:
    struct LoadedApplet {
        QString name;
        QString id;
        QString displayName;
        QString settingsPath;
        bool stretch = false;
        PanelApplet *applet = nullptr;
        QWidget *widget = nullptr;
    };

    void loadsettings();
    void loadplugins();
    void clear_applets();
    void addplugin(const QString &name, const QString &instanceId);
    const LoadedApplet *appletForWidget(const QWidget *widget) const;
    void showContextMenu(QWidget *clicked);

    int numofstretchplugs = 0;
    QSettings *settings = new QSettings("Forest", "Panel", this);
    QBoxLayout *wlayout = nullptr;
    QList<LoadedApplet> loaded_applets;
    ToplevelTracker *toplevel_tracker = nullptr;
    AppIndex *app_index = nullptr;
    QMenu *context_menu = nullptr;
    AutoHideManager *autohide_manager = nullptr;
    GeometryManager *geometry_manager = nullptr;
    panelQFrame *pframe = nullptr;
};

#endif // PANEL_H
