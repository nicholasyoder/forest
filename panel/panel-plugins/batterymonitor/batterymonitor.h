// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef BATTERYMONITOR_H
#define BATTERYMONITOR_H

#include <QHash>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <functional>

#include "panelbutton.h"
#include "panelpluginterface.h"
#include "popup.h"

class BatteryPopup;
class QAction;
class QMenu;
class UPowerBackend;
struct BatteryInfo;

class batterymonitor : public panelbutton, public PanelApplet {
    Q_OBJECT

public:
    explicit batterymonitor(QWidget *parent = nullptr);
    ~batterymonitor() override;

    QWidget *widget() override { return this; }
    void reloadSettings() override;
    void populateContextMenu(QMenu *menu, QWidget *target) override;

protected:
    void changeEvent(QEvent *event) override;

private slots:
    void onBackendChanged();
    void togglePopup();
    void executeCriticalAction();

private:
    void loadSettings();
    void updateUi();
    void updateIcon(const QStringList &candidates);
    void checkAlerts(bool hasSystem, const BatteryInfo &systemDev,
                     const QList<BatteryInfo> &peripherals);
    void sendNotification(const QString &summary, const QString &body, const QString &icon,
                          quint8 urgency, qint32 timeoutMs, quint32 replaceId,
                          std::function<void(quint32)> onId = {});
    void closeNotification(quint32 id);

    UPowerBackend *m_backend = nullptr;
    BatteryPopup *m_content = nullptr;
    popup *m_popup = nullptr;
    QTimer *m_criticalTimer = nullptr;

    // Last lookup's candidates; hasThemeIcon() only runs again when they change.
    QStringList m_iconCandidates;

    bool m_showPeripherals = false;
    bool m_lowNotifyEnabled = true;
    int m_lowThreshold = 15;
    int m_criticalThreshold = 5;
    QString m_criticalAction = QStringLiteral("notify");

    struct PeripheralAlertState {
        quint32 notifId = 0;
        bool seenDisconnected = false;
    };

    bool m_lowNotified = false;
    bool m_criticalNotified = false;
    quint32 m_sysNotificationId = 0;
    QHash<QString, PeripheralAlertState> m_peripheralAlerts;
};

class BatteryMonitorFactory : public QObject, public PanelAppletFactory {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "batterymonitor.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &, QWidget *parent = nullptr) override {
        return new batterymonitor(parent);
    }
};

#endif // BATTERYMONITOR_H
