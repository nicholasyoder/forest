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

class DevicesPlugin : public panelbutton, public panelpluginterface {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "forest.panel.devices.plugin" FILE "devices.json")
    Q_INTERFACES(panelpluginterface)

public:
    DevicesPlugin();
    ~DevicesPlugin() override;

    void setupPlug(QBoxLayout *layout, QList<QAction *> itemlist) override;
    void closePlug() override { close(); deleteLater(); }
    void reloadSettings() override;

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

    QMenu *m_menu = nullptr;
    QAction *m_hideEmptyAction = nullptr;
    QAction *m_showInternalAction = nullptr;
    DevicesPopup *m_content = nullptr;
    popup *m_popup = nullptr;
    QDBusServiceWatcher *m_watcher = nullptr;
};

#endif // DEVICESPLUGIN_H
