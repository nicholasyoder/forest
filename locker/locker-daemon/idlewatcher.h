// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef IDLEWATCHER_H
#define IDLEWATCHER_H

#include <QObject>

#include "idletimers.h"
#include "lockersettings.h"

// The locker's idle policy: which thresholds apply given the settings, lock and inhibitors.
class IdleWatcher : public QObject {
    Q_OBJECT
public:
    enum Threshold { Dim, DisplayOff, LockedDisplayOff };
    Q_ENUM(Threshold)

    explicit IdleWatcher(QObject *parent = nullptr);

    void configure(const LockerConfig &config);
    void setLocked(bool locked);
    // org.freedesktop.ScreenSaver inhibitors: suspend the unlocked thresholds.
    void setInhibited(bool inhibited);
    // Restarts every threshold's timer, as if the user had just been active.
    void rearm();

signals:
    void idled(IdleWatcher::Threshold threshold);
    void resumed();

private:
    int timeoutFor(Threshold threshold) const;
    // Re-arms only thresholds whose timeout changed, so the others keep their timers.
    void sync();

    IdleTimers m_timers;
    LockerConfig m_config;
    bool m_locked = false;
    bool m_inhibited = false;
};

#endif // IDLEWATCHER_H
