// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANEL_H
#define PANEL_H

#include <QAction>
#include <QBoxLayout>
#include <QFrame>
#include <QSettings>
#include <QtDBus>

#include "../../library/pluginutills/app_plugin_interface.h"
#include "../panel-library/panelpluginterface.h"
#include "autohidemanager.h"
#include "geometrymanager.h"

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
    Q_PLUGIN_METADATA(IID "forest.app.panel.plugin")
    Q_INTERFACES(app_plugin_interface)

public:
    panel();
    ~panel();

    //begin pluginterface
    void setupPlug();
    //end pluginterface

public slots:
    Q_SCRIPTABLE void reloadsettings(){settings->sync(); loadsettings();}
    Q_SCRIPTABLE void reloadplugins();
    // settings_path is the applet's "settings" metadata, e.g. "desktop/panel/clock".
    Q_SCRIPTABLE void reloadappletsettings(const QString &settings_path);

private slots:
    void showsettings();
    void update_panel_size();

private:
    void loadsettings();
    void loadplugins();
    void addplugin(QString path);

    //put zeroes before single digit numbers
    QString pnum(int number) {if(number<10) return "0"+QString::number(number); else return QString::number(number);}

    int numofstretchplugs = 0;
    QAction *settingsaction = nullptr; // shared by every plugin's menu
    QSettings *settings = new QSettings("Forest","Panel");
    QBoxLayout *wlayout;
    panelpluginterface *pluginterface;
    QList<panelpluginterface*> pluglist;
    QHash<QString, panelpluginterface*> settings_plugs; // settings path -> applet
    AutoHideManager* autohide_manager = nullptr;
    GeometryManager* geometry_manager = nullptr;
    panelQFrame *pframe = nullptr;
};

#endif // PANEL_H
