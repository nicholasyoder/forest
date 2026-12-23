// SPDX-License-Identifier: LGPL-3.0-or-later

#include "idlewatcher.h"

namespace {

// Dim warning shown this long before the displays turn off.
constexpr int DimLeadMs = 10000;

} // namespace

IdleWatcher::IdleWatcher(QObject *parent)
    : QObject(parent)
{
    connect(&m_timers, &IdleTimers::idled, this, [this](int id) { emit idled(static_cast<Threshold>(id)); });
    connect(&m_timers, &IdleTimers::resumed, this, &IdleWatcher::resumed);
}

void IdleWatcher::configure(const LockerConfig &config)
{
    m_config = config;
    sync();
}

void IdleWatcher::setLocked(bool locked)
{
    m_locked = locked;
    sync();
}

void IdleWatcher::setInhibited(bool inhibited)
{
    m_inhibited = inhibited;
    sync();
}

void IdleWatcher::rearm()
{
    // Emits resumed() if idle.
    m_timers.clear();
    sync();
}

int IdleWatcher::timeoutFor(Threshold threshold) const
{
    switch (threshold) {
    case Dim:
        if (m_locked || m_inhibited || !m_config.dimBeforeDisplayOff || m_config.displayOffMs() <= DimLeadMs)
            return 0;
        return m_config.displayOffMs() - DimLeadMs;
    case DisplayOff:
        // Bus inhibitors can't tell whether their window is visible, so the lock overrides them.
        return !m_inhibited || m_locked ? m_config.displayOffMs() : 0;
    case LockedDisplayOff:
        return m_locked ? m_config.lockedDisplayOffMs() : 0;
    }
    return 0;
}

void IdleWatcher::sync()
{
    for (Threshold threshold : {Dim, DisplayOff, LockedDisplayOff})
        m_timers.setTimeout(threshold, timeoutFor(threshold));
}
