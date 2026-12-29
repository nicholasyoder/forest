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

class quicklaunch : public QWidget, public PanelApplet {
    Q_OBJECT

public:
    explicit quicklaunch(const PanelAppletContext &context, QWidget *parent = nullptr);

    QWidget *widget() override { return this; }
    void reloadSettings() override { reloadlaunchers(); }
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
    void updateplaceholder();
    launcher *launcherForWidget(QWidget *target) const;
    void removelauncher(launcher *target);

    QList<launcher*> launcherlist;
    QBoxLayout *basehlayout = nullptr;
    QWidget *placeholder = nullptr;
    QSettings *settings = nullptr;
};

class QuicklaunchFactory : public QObject, public PanelAppletFactory {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "quicklaunch.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) override {
        return new quicklaunch(context, parent);
    }
};

#endif // QUICKLAUNCH_H
