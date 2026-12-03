// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CLIPBOARDPLUGIN_H
#define CLIPBOARDPLUGIN_H

#include "clipboarditem.h"
#include "panelbutton.h"
#include "panelpluginterface.h"
#include "popup.h"

#include <QList>

class ClipboardPopup;
class QAction;
class QDBusServiceWatcher;
class QMenu;

class ClipboardPlugin : public panelbutton, panelpluginterface {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.panel.clipboard")
    Q_PLUGIN_METADATA(IID "forest.panel.clipboard.plugin" FILE "clipboard.json")
    Q_INTERFACES(panelpluginterface)

public:
    ClipboardPlugin();
    ~ClipboardPlugin() override;

    void setupPlug(QBoxLayout *layout, QList<QAction *> itemlist) override;
    void closePlug() override { close(); deleteLater(); }
    void reloadSettings() override;

public slots:
    // D-Bus (hotkeys) passes an xdg-activation token for keyboard focus.
    Q_SCRIPTABLE void toggle(const QString &activationToken = QString());
    Q_SCRIPTABLE void show(const QString &activationToken = QString());
    Q_SCRIPTABLE void hide();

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

    QMenu *m_menu = nullptr;
    QAction *m_pauseAction = nullptr;
    QAction *m_clearAction = nullptr;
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

#endif // CLIPBOARDPLUGIN_H
