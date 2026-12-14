// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CLIPBOARDPLUGIN_H
#define CLIPBOARDPLUGIN_H

#include "clipboarditem.h"
#include "panelbutton.h"
#include "panelpluginterface.h"
#include "popup.h"

#include <QList>
#include <QPointer>

class ClipboardFactory;
class ClipboardPopup;
class QDBusServiceWatcher;
class QMenu;

class ClipboardPlugin : public panelbutton, public PanelApplet {
    Q_OBJECT

public:
    explicit ClipboardPlugin(ClipboardFactory *factory, QWidget *parent = nullptr);
    ~ClipboardPlugin() override;

    QWidget *widget() override { return this; }
    void reloadSettings() override;
    void populateContextMenu(QMenu *menu, QWidget *target) override;

    bool isPopupVisible() const { return m_popup && m_popup->isVisible(); }
    void toggle(const QString &activationToken = QString());
    void show(const QString &activationToken = QString());
    void hide();

protected:
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void refresh();
    void refreshStatus();
    void onPausedChanged(bool paused);
    void onAvailabilityChanged(bool available);

private:
    void loadAppletSettings();
    void updateIcon();
    void updateButtonState();
    void applyItems();
    bool isAvailable() const { return m_dbusReachable && m_protocolAvailable; }
    void callService(const QString &method, const QVariantList &args = {});

    QPointer<ClipboardFactory> m_factory;
    ClipboardPopup *m_content = nullptr;
    popup *m_popup = nullptr;
    QDBusServiceWatcher *m_watcher = nullptr;

    QList<clipboard::ClipboardItem> m_items;
    quint64 m_refreshSeq = 0;
    int m_totalItemCount = 0;
    bool m_dbusReachable = false;
    bool m_protocolAvailable = false;
    bool m_paused = false;
    bool m_hideWhenEmpty = clipboardconfig::hide_when_empty_default;
};

class ClipboardFactory : public QObject, public PanelAppletFactory {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.panel.clipboard")
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "clipboard.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    ~ClipboardFactory() override;

    PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) override;
    void unregisterInstance(ClipboardPlugin *instance);

public slots:
    // D-Bus (hotkeys) passes an xdg-activation token for keyboard focus.
    Q_SCRIPTABLE void toggle(const QString &activationToken = QString());
    Q_SCRIPTABLE void show(const QString &activationToken = QString());
    Q_SCRIPTABLE void hide();

private:
    void syncDbusRegistration();

    QList<QPointer<ClipboardPlugin>> m_instances;
    bool m_dbusRegistered = false;
};

#endif // CLIPBOARDPLUGIN_H
