// SPDX-License-Identifier: LGPL-3.0-or-later

#include "batterymonitor.h"
#include "batteryconfig.h"
#include "batterypopup.h"
#include "panelanchor.h"
#include "upowerbackend.h"

#include <QAction>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QMenu>
#include <QSettings>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace {

constexpr int kCriticalGraceMs = 30 * 1000;
constexpr double kHysteresisPercent = 2.0;

QString firstThemeIconName(const QStringList &names, const QString &fallback) {
    for (const QString &name : names) {
        if (!name.isEmpty() && QIcon::hasThemeIcon(name))
            return name;
    }
    return fallback;
}

QString formatTooltipLine(const BatteryInfo &info, int index, int count) {
    const QString status = info.statusText();
    if (status.isEmpty())
        return QStringLiteral("%1: %2").arg(info.displayName(index, count), info.levelText());
    return QStringLiteral("%1: %2 (%3)").arg(info.displayName(index, count), info.levelText(), status);
}

} // namespace

batterymonitor::batterymonitor() : panelbutton(Icon) {}

batterymonitor::~batterymonitor() {
    delete m_menu;
    delete m_popup;
}

void batterymonitor::setupPlug(QBoxLayout *layout, QList<QAction *> itemlist) {
    layout->addWidget(this);

    loadSettings();

    m_menu = new QMenu;
    m_menu->addActions(itemlist);

    m_showPeripheralsAction = m_menu->addAction(tr("Show peripheral batteries"));
    m_showPeripheralsAction->setCheckable(true);
    m_showPeripheralsAction->setChecked(m_showPeripherals);
    connect(m_showPeripheralsAction, &QAction::toggled, this, [this](bool checked) {
        m_showPeripherals = checked;
        QSettings s(QStringLiteral("Forest"), QStringLiteral("Forest"));
        s.setValue(QLatin1String(batteryconfig::show_peripherals), m_showPeripherals);
        if (!m_showPeripherals) {
            for (const auto &state : std::as_const(m_peripheralAlerts))
                closeNotification(state.notifId);
            m_peripheralAlerts.clear();
        }
        onBackendChanged();
    });

    m_content = new BatteryPopup;
    auto *popupLayout = new QVBoxLayout;
    popupLayout->setContentsMargins(0, 0, 0, 0);
    popupLayout->addWidget(m_content);
    m_popup = new popup(popupLayout, this, CenteredOnWidget);

    m_criticalTimer = new QTimer(this);
    m_criticalTimer->setSingleShot(true);
    connect(m_criticalTimer, &QTimer::timeout, this, &batterymonitor::executeCriticalAction);

    connect(this, &panelbutton::leftclicked, this, &batterymonitor::togglePopup);
    connect(this, &panelbutton::rightclicked, this, [this] {
        popupMenuOnLauncher(m_menu, this, CenteredOnWidget);
    });

    m_backend = new UPowerBackend(this);
    connect(m_backend, &UPowerBackend::changed, this, &batterymonitor::onBackendChanged);
    updateUi();
    m_backend->start();
}

void batterymonitor::reloadSettings() {
    loadSettings();
    if (m_showPeripheralsAction) {
        const QSignalBlocker blocker(m_showPeripheralsAction);
        m_showPeripheralsAction->setChecked(m_showPeripherals);
    }
    if (!m_showPeripherals) {
        for (const auto &state : std::as_const(m_peripheralAlerts))
            closeNotification(state.notifId);
        m_peripheralAlerts.clear();
    }
    if (m_criticalAction == QLatin1String(batteryconfig::action_notify))
        m_criticalTimer->stop();
    onBackendChanged();
}

void batterymonitor::loadSettings() {
    QSettings s(QStringLiteral("Forest"), QStringLiteral("Forest"));
    m_showPeripherals = s.value(QLatin1String(batteryconfig::show_peripherals),
                                batteryconfig::show_peripherals_default).toBool();
    m_lowNotifyEnabled = s.value(QLatin1String(batteryconfig::low_notify_enabled),
                                 batteryconfig::low_notify_enabled_default).toBool();
    m_lowThreshold = qBound(5, s.value(QLatin1String(batteryconfig::low_threshold),
                                       batteryconfig::low_threshold_default).toInt(), 50);
    m_criticalThreshold = qBound(2, s.value(QLatin1String(batteryconfig::critical_threshold),
                                            batteryconfig::critical_threshold_default).toInt(), 30);
    if (m_lowNotifyEnabled && m_criticalThreshold >= m_lowThreshold)
        m_criticalThreshold = qMax(2, m_lowThreshold - 1);

    const QString action = s.value(QLatin1String(batteryconfig::critical_action),
                                   QLatin1String(batteryconfig::critical_action_default)).toString();
    if (action == QLatin1String(batteryconfig::action_suspend)
        || action == QLatin1String(batteryconfig::action_hibernate)) {
        m_criticalAction = action;
    } else {
        m_criticalAction = QLatin1String(batteryconfig::action_notify);
    }
}

void batterymonitor::changeEvent(QEvent *event) {
    if (event->type() == QEvent::ThemeChange) {
        m_iconCandidates.clear();
        updateUi();
    }
    panelbutton::changeEvent(event);
}

void batterymonitor::onBackendChanged() {
    updateUi();
}

void batterymonitor::updateUi() {
    const bool hasSys = m_backend && m_backend->hasSystemBattery();
    const QList<BatteryInfo> sysList = m_backend ? m_backend->systemBatteries() : QList<BatteryInfo>{};
    const QList<BatteryInfo> periphs = (m_backend && m_showPeripherals)
        ? m_backend->peripheralBatteries()
        : QList<BatteryInfo>{};

    const BatteryInfo primarySys = (m_backend && m_backend->displayDevice().isSystemBattery())
        ? m_backend->displayDevice()
        : (!sysList.isEmpty() ? sysList.first() : BatteryInfo{});

    // Panel icon: system DisplayDevice when present, else lowest-charged peripheral.
    QStringList candidates;
    if (hasSys) {
        candidates = primarySys.batteryIconCandidates();
    } else if (!periphs.isEmpty()) {
        const BatteryInfo *lowest = &periphs.first();
        for (const BatteryInfo &dev : periphs) {
            if (dev.effectivePercentage() < lowest->effectivePercentage())
                lowest = &dev;
        }
        candidates = lowest->batteryIconCandidates();
    } else {
        candidates << QStringLiteral("battery-missing") << QStringLiteral("battery-missing-symbolic");
    }
    updateIcon(candidates);

    QStringList tipLines;
    if (hasSys) {
        if (sysList.size() <= 1) {
            tipLines << formatTooltipLine(primarySys, 0, 1);
        } else {
            for (int i = 0; i < sysList.size(); ++i)
                tipLines << formatTooltipLine(sysList.at(i), i, sysList.size());
        }
    }
    for (const BatteryInfo &dev : periphs)
        tipLines << formatTooltipLine(dev, 0, 1);
    setToolTip(tipLines.join(QLatin1Char('\n')));

    setVisible(hasSys || !periphs.isEmpty());

    if (m_content) {
        m_content->setDevices(sysList, periphs, m_lowThreshold, m_criticalThreshold);
        if (m_popup && m_popup->isVisible())
            m_popup->adjustSize();
    }

    checkAlerts(hasSys, primarySys, periphs);
}

void batterymonitor::updateIcon(const QStringList &candidates) {
    if (candidates == m_iconCandidates)
        return;
    m_iconCandidates = candidates;

    for (const QString &name : candidates) {
        if (QIcon::hasThemeIcon(name)) {
            setIcon(QIcon::fromTheme(name));
            return;
        }
    }
    setIcon(QIcon());
}

void batterymonitor::togglePopup() {
    if (!m_popup)
        return;
    if (m_popup->isVisible())
        m_popup->closepopup();
    else
        m_popup->showpopup();
}

void batterymonitor::checkAlerts(bool hasSystem, const BatteryInfo &systemDev,
                                 const QList<BatteryInfo> &peripherals) {
    // System battery alerts (low notification + critical notification/action).
    if (!hasSystem || !systemDev.isDischarging()) {
        m_lowNotified = false;
        m_criticalNotified = false;
        if (m_criticalTimer && m_criticalTimer->isActive())
            m_criticalTimer->stop();
        if (m_sysNotificationId != 0) {
            closeNotification(m_sysNotificationId);
            m_sysNotificationId = 0;
        }
    } else {
        const double pct = systemDev.effectivePercentage();
        const bool isCritical = systemDev.isCoarse()
            ? (systemDev.warningLevel >= BatteryInfo::WarningCritical
               || systemDev.batteryLevel == BatteryInfo::CoarseCritical)
            : (pct <= m_criticalThreshold);
        const bool isLow = systemDev.isCoarse()
            ? (systemDev.warningLevel == BatteryInfo::WarningLow
               || systemDev.batteryLevel == BatteryInfo::CoarseLow)
            : (pct <= m_lowThreshold);

        if (isCritical) {
            if (!m_criticalNotified) {
                m_criticalNotified = true;
                m_lowNotified = true;

                QString body;
                if (m_criticalAction == QLatin1String(batteryconfig::action_suspend)) {
                    body = tr("Battery is critically low (%1). Suspending in 30 seconds — connect to power to cancel.")
                               .arg(systemDev.levelText());
                    m_criticalTimer->start(kCriticalGraceMs);
                } else if (m_criticalAction == QLatin1String(batteryconfig::action_hibernate)) {
                    body = tr("Battery is critically low (%1). Hibernating in 30 seconds — connect to power to cancel.")
                               .arg(systemDev.levelText());
                    m_criticalTimer->start(kCriticalGraceMs);
                } else {
                    body = tr("Battery is critically low (%1). Connect to power immediately.")
                               .arg(systemDev.levelText());
                }

                sendNotification(tr("Battery Critically Low"), body, QStringLiteral("battery-caution"),
                                 /*urgency=*/2, /*timeoutMs=*/0, m_sysNotificationId,
                                 [this](quint32 id) { m_sysNotificationId = id; });
            }
        } else if (m_lowNotifyEnabled && isLow) {
            if (!m_lowNotified) {
                m_lowNotified = true;
                const QString status = systemDev.statusText();
                const QString body = status.contains(QStringLiteral("left"))
                    ? tr("Battery is at %1 (%2). Connect to power soon.")
                          .arg(systemDev.levelText(), status.section(QStringLiteral("· "), 1))
                    : tr("Battery is at %1. Connect to power soon.").arg(systemDev.levelText());
                sendNotification(tr("Battery Low"), body, QStringLiteral("battery-low"),
                                 /*urgency=*/1, /*timeoutMs=*/-1, m_sysNotificationId,
                                 [this](quint32 id) { m_sysNotificationId = id; });
            }
        }

        if (!systemDev.isCoarse()) {
            if (pct > m_criticalThreshold + kHysteresisPercent) {
                m_criticalNotified = false;
                if (m_criticalTimer && m_criticalTimer->isActive())
                    m_criticalTimer->stop();
            }
            if (pct > m_lowThreshold + kHysteresisPercent)
                m_lowNotified = false;
        }
    }

    // Peripheral low-battery alerts (notify-only, never power actions).
    // Keyed by stable hardware id; rearms only on charging or normal-level reconnect.
    QSet<QString> presentKeys;
    for (const BatteryInfo &dev : peripherals) {
        const QString key = dev.stableId();
        presentKeys.insert(key);

        const bool plugged = dev.isCharging() || dev.isFullyCharged()
            || dev.state == BatteryInfo::StatePendingCharge;
        const bool periphLow = !plugged && (
            dev.warningLevel >= BatteryInfo::WarningLow
            || (dev.isCoarse() && (dev.batteryLevel == BatteryInfo::CoarseLow
                                   || dev.batteryLevel == BatteryInfo::CoarseCritical))
            || (!dev.isCoarse() && dev.percentage > 0.0 && dev.percentage <= m_lowThreshold));
        const bool normalLevel = !periphLow && (
            (dev.isCoarse() && dev.batteryLevel >= BatteryInfo::CoarseNormal)
            || (!dev.isCoarse() && dev.percentage > m_lowThreshold + kHysteresisPercent));

        if (auto it = m_peripheralAlerts.find(key); it != m_peripheralAlerts.end()) {
            if (plugged || (it->seenDisconnected && normalLevel)) {
                closeNotification(it->notifId);
                m_peripheralAlerts.erase(it);
            } else {
                it->seenDisconnected = false;
            }
        } else if (periphLow) {
            m_peripheralAlerts.insert(key, {});
            const QString icon = firstThemeIconName(dev.deviceIconCandidates(), QStringLiteral("battery-low"));
            const QString body = dev.isCoarse()
                ? tr("Battery level is %1.").arg(dev.levelText().toLower())
                : tr("Battery is at %1.").arg(dev.levelText());
            sendNotification(tr("%1 Battery Low").arg(dev.displayName()), body, icon,
                             /*urgency=*/1, /*timeoutMs=*/-1, 0,
                             [this, key](quint32 id) {
                                 if (auto it = m_peripheralAlerts.find(key);
                                         it != m_peripheralAlerts.end() && !it->seenDisconnected) {
                                     it->notifId = id;
                                 } else {
                                     closeNotification(id);
                                 }
                             });
        }
    }

    for (auto it = m_peripheralAlerts.begin(); it != m_peripheralAlerts.end(); ++it) {
        if (!presentKeys.contains(it.key())) {
            if (it->notifId != 0) {
                closeNotification(it->notifId);
                it->notifId = 0;
            }
            it->seenDisconnected = true;
        }
    }
}

void batterymonitor::executeCriticalAction() {
    if (!m_backend || !m_backend->hasSystemBattery())
        return;

    const QList<BatteryInfo> sysList = m_backend->systemBatteries();
    const BatteryInfo sys = m_backend->displayDevice().isSystemBattery()
        ? m_backend->displayDevice()
        : (!sysList.isEmpty() ? sysList.first() : BatteryInfo{});

    if (!sys.isDischarging())
        return;
    const bool stillCritical = sys.isCoarse()
        ? (sys.warningLevel >= BatteryInfo::WarningCritical
           || sys.batteryLevel == BatteryInfo::CoarseCritical)
        : (sys.effectivePercentage() <= m_criticalThreshold);
    if (!stillCritical)
        return;

    QString method;
    if (m_criticalAction == QLatin1String(batteryconfig::action_suspend))
        method = QStringLiteral("Suspend");
    else if (m_criticalAction == QLatin1String(batteryconfig::action_hibernate))
        method = QStringLiteral("Hibernate");
    else
        return;

    // interactive=false so unattended critical power action doesn't block on polkit.
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"),
        QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"),
        method);
    msg << false;

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, method](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) {
            qWarning() << "batterymonitor: login1" << method << "failed:" << w->error().message();
            sendNotification(tr("Battery Power Action Failed"),
                             tr("Could not %1: %2").arg(method.toLower(), w->error().message()),
                             QStringLiteral("dialog-warning"), /*urgency=*/2, /*timeoutMs=*/0, 0);
        }
    });
}

void batterymonitor::sendNotification(const QString &summary, const QString &body, const QString &icon,
                                      quint8 urgency, qint32 timeoutMs, quint32 replaceId,
                                      std::function<void(quint32)> onId) {
    if (!QDBusConnection::sessionBus().isConnected())
        return;

    QVariantMap hints;
    hints.insert(QStringLiteral("urgency"), QVariant::fromValue<uchar>(urgency));
    hints.insert(QStringLiteral("category"), QStringLiteral("device"));

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("Notify"));
    msg << QStringLiteral("Battery Monitor") << replaceId << icon << summary << body
        << QStringList() << hints << timeoutMs;

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [onId = std::move(onId)](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<quint32> reply = *w;
        w->deleteLater();
        if (reply.isValid() && onId)
            onId(reply.value());
    });
}

void batterymonitor::closeNotification(quint32 id) {
    if (id == 0 || !QDBusConnection::sessionBus().isConnected())
        return;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("CloseNotification"));
    msg << id;
    QDBusConnection::sessionBus().asyncCall(msg);
}
