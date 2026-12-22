// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbarfactory.h"

#include "appindex.h"
#include "taskbarapplet.h"
#include "topleveltracker.h"
#include "toplevelwindow.h"

#include <QDBusConnection>

PanelApplet *TaskbarFactory::create(const PanelAppletContext &context, QWidget *parent)
{
    if (!context.appIndex)
        return nullptr;

    ToplevelTracker *tracker = context.toplevelTracker;
    if (!m_model) {
        m_model = new TaskbarModel(context.appIndex, this);
        const auto drop = [model = m_model] { delete model; };
        connect(context.appIndex, &QObject::destroyed, this, drop);
        if (tracker) {
            trackToplevels(tracker, m_model);
            connect(tracker, &QObject::destroyed, this, drop);
        }
        if (!m_entries)
            m_entries = new LauncherEntries(QDBusConnection::sessionBus(), this);
        m_entries->setModel(m_model);
    }
    const auto isHere = [tracker](TaskbarWindow *window) {
        return !tracker || tracker->isOnActiveWorkspace(static_cast<ToplevelWindow *>(window)->handle());
    };
    auto *applet = new TaskbarApplet(m_model, isHere, context, parent, m_entries);
    if (m_applets++ == 0)
        m_entries->acquireName();
    connect(applet, &QObject::destroyed, this, [this] {
        if (--m_applets == 0)
            m_entries->releaseName();
    });
    return applet;
}
