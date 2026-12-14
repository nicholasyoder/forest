// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef QUICKLAUNCH_H
#define QUICKLAUNCH_H

#include <QBoxLayout>
#include <QList>
#include <QPointer>
#include <QSettings>
#include <QWidget>

#include "launcher.h"
#include "panelpluginterface.h"

class QuicklaunchFactory;

class quicklaunch : public QWidget, public PanelApplet {
    Q_OBJECT

public:
    explicit quicklaunch(QuicklaunchFactory *factory, const PanelAppletContext &context,
                         QWidget *parent = nullptr);
    ~quicklaunch() override;

    QWidget *widget() override { return this; }
    void onPanelEdgeChanged(Qt::Edge edge, Qt::Orientation orientation) override;
    void populateContextMenu(QMenu *menu, QWidget *target) override;
    QWidget *contextMenuAnchor(QWidget *target) override;

public slots:
    void reloadlaunchers();
    void movelauncher(launcher *l, bool up);
    void savelaunchermove();

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void loadlaunchers();
    launcher *launcherForWidget(QWidget *target) const;
    void removelauncher(launcher *target);

    QPointer<QuicklaunchFactory> m_factory;
    QList<launcher*> launcherlist;
    QBoxLayout *basehlayout = nullptr;
    QSettings *settings = nullptr;
};

class QuicklaunchFactory : public QObject, public PanelAppletFactory {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.panel.quicklaunch")
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "quicklaunch.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    ~QuicklaunchFactory() override;

    PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) override;
    void unregisterInstance(quicklaunch *instance);
    void notifyLaunchersChanged(quicklaunch *origin = nullptr);

public slots:
    Q_SCRIPTABLE void addlauncher(QString desktopfilepath);

private:
    void syncDbusRegistration();

    QList<QPointer<quicklaunch>> m_instances;
    bool m_dbusRegistered = false;
};

#endif // QUICKLAUNCH_H
