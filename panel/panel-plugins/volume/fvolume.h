// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FVOLUME_H
#define FVOLUME_H

#include "panelbutton.h"
#include "panelpluginterface.h"
#include "popup.h"
#include "volumestate.h"

#include <QMenu>
#include <QSet>
#include <QString>

class QAction;
class QDBusServiceWatcher;
class VolumePopup;

class fvolume : public panelbutton, public PanelApplet {
    Q_OBJECT

public:
    explicit fvolume(QWidget *parent = nullptr);
    ~fvolume() override;

    QWidget *widget() override { return this; }
    void reloadSettings() override;
    void populateContextMenu(QMenu *menu, QWidget *target) override;

protected:
    void wheelEvent(QWheelEvent *event) override;

private slots:
    void refresh();
    void toggleMute();
    void toggleMicMute();
    void handleMouseReleased(QMouseEvent *event);
    void onVolumeRequested(const QString &sinkName, int percent);
    void onMuteRequested(const QString &sinkName, bool muted);
    void onDefaultSinkRequested(const QString &sinkName);
    void onSourceVolumeRequested(const QString &sourceName, int percent);
    void onSourceMuteRequested(const QString &sourceName, bool muted);
    void onDefaultSourceRequested(const QString &sourceName);

private:
    void loadPopupSettings();
    void updateButton();
    void callService(const QString &method, const QVariantList &args = {});

    volume::VolumeState m_state;
    QSet<QString> m_hiddenSinks;
    QSet<QString> m_hiddenSources;
    bool m_showInputs = volumeconfig::show_inputs_default;
    int m_wheelAccum = 0;
    quint64 m_refreshSeq = 0;

    VolumePopup *m_content = nullptr;
    popup *m_popup = nullptr;
    QDBusServiceWatcher *m_watcher = nullptr;
};

class VolumeFactory : public QObject, public PanelAppletFactory {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "volume.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &, QWidget *parent = nullptr) override {
        return new fvolume(parent);
    }
};

#endif // FVOLUME_H
