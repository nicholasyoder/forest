// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef DEVICESPLUGIN_H
#define DEVICESPLUGIN_H

#include "mountitem.h"
#include "panelbutton.h"
#include "panelpluginterface.h"
#include "popup.h"

#include <QList>

class DevicesPopup;
class QAction;
class QDBusServiceWatcher;
class QMenu;

class DevicesPlugin : public panelbutton, public PanelApplet {
    Q_OBJECT

public:
    explicit DevicesPlugin(QWidget *parent = nullptr);
    ~DevicesPlugin() override;

    QWidget *widget() override { return this; }
    void reloadSettings() override;
    void populateContextMenu(QMenu *menu, QWidget *target) override;

protected:
    void changeEvent(QEvent *event) override;

private slots:
    void refresh();
    void togglePopup();
    void onOpenRequested(const QString &id);
    void onMountRequested(const QString &id);
    void onUnmountRequested(const QString &id);
    void onEjectRequested(const QString &id);

private:
    void updateIcon();
    void applyItems();
    static void callAction(const QString &method, const QString &id);
    static void callOpen(const QString &id, const QString &token);

    QList<mounts::MountItem> m_allItems;
    bool m_hideWhenEmpty = false;
    bool m_showInternal = false;

    DevicesPopup *m_content = nullptr;
    popup *m_popup = nullptr;
    QDBusServiceWatcher *m_watcher = nullptr;
};

class DevicesFactory : public QObject, public PanelAppletFactory {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "devices.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &, QWidget *parent = nullptr) override {
        return new DevicesPlugin(parent);
    }
};

#endif // DEVICESPLUGIN_H
