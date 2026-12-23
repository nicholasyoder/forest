// SPDX-License-Identifier: LGPL-3.0-or-later

#include "idletimers.h"

#include <algorithm>

#include <QDebug>
#include <QGuiApplication>
#include <QWaylandClientExtension>
#include <qguiapplication_platform.h>

#include "qwayland-ext-idle-notify-v1.h"

class IdleNotifier : public QWaylandClientExtensionTemplate<IdleNotifier, &QtWayland::ext_idle_notifier_v1::destroy>,
                     public QtWayland::ext_idle_notifier_v1 {
public:
    IdleNotifier() : QWaylandClientExtensionTemplate(1) { initialize(); }
};

class IdleNotification : public QtWayland::ext_idle_notification_v1 {
public:
    IdleNotification(IdleTimers *timers, int id, int timeoutMs, ::ext_idle_notification_v1 *object)
        : QtWayland::ext_idle_notification_v1(object), m_timers(timers), m_id(id), m_timeoutMs(timeoutMs) {}
    ~IdleNotification() override { destroy(); }

    int id() const { return m_id; }
    int timeoutMs() const { return m_timeoutMs; }
    bool isIdle() const { return m_idle; }

protected:
    void ext_idle_notification_v1_idled() override
    {
        m_idle = true;
        emit m_timers->idled(m_id);
    }

    void ext_idle_notification_v1_resumed() override
    {
        m_idle = false;
        emit m_timers->resumed();
    }

private:
    IdleTimers *m_timers;
    int m_id;
    int m_timeoutMs;
    bool m_idle = false;
};

IdleTimers::IdleTimers(QObject *parent)
    : QObject(parent)
    , m_notifier(new IdleNotifier)
{
    m_notifier->setParent(this);
    if (!isValid())
        qWarning() << "Compositor lacks ext-idle-notify-v1: idle actions disabled";
}

IdleTimers::~IdleTimers()
{
    qDeleteAll(m_notifications);
}

bool IdleTimers::isValid() const
{
    return m_notifier->isActive();
}

void IdleTimers::setTimeout(int id, int timeoutMs)
{
    auto it = std::find_if(m_notifications.begin(), m_notifications.end(),
                           [id](IdleNotification *n) { return n->id() == id; });
    if (it != m_notifications.end()) {
        if ((*it)->timeoutMs() == timeoutMs)
            return;
        remove(*it);
    }
    if (timeoutMs <= 0 || !isValid())
        return;
    auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!app || !app->seat())
        return;
    m_notifications.append(new IdleNotification(this, id, timeoutMs,
                                                m_notifier->get_idle_notification(timeoutMs, app->seat())));
}

void IdleTimers::clear()
{
    while (!m_notifications.isEmpty())
        remove(m_notifications.last());
}

void IdleTimers::remove(IdleNotification *notification)
{
    m_notifications.removeOne(notification);
    bool wasIdle = notification->isIdle();
    delete notification;
    // Its resumed would never arrive; any still-idle notification will deliver one.
    if (wasIdle && std::none_of(m_notifications.begin(), m_notifications.end(),
                                [](IdleNotification *n) { return n->isIdle(); }))
        emit resumed();
}
