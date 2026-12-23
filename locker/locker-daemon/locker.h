// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef LOCKER_H
#define LOCKER_H

#include <QObject>
#include <QPointer>

#include "displaypower.h"
#include "displaypowerservice.h"
#include "idlewatcher.h"
#include "lockersettings.h"
#include "locksupervisor.h"
#include "logind.h"
#include "screensaver.h"

class layeroverlay;

// Ties idle thresholds, display power, the lockscreen, logind and the ScreenSaver service together.
class Locker : public QObject {
    Q_OBJECT
public:
    explicit Locker(QObject *parent = nullptr);

    void start();
    bool isLocked() const { return m_supervisor.state() != LockSupervisor::Unlocked; }

private:
    void applySettings();
    void idled(IdleWatcher::Threshold threshold);
    void resumed();
    void activitySimulated();
    void lockFailed();
    void lockStateChanged(LockSupervisor::State state);
    void prepareForSleep(bool start);
    void finishSleepLock();
    void showDim();
    void hideDim();

    LockerSettings m_settings;
    IdleWatcher m_idle;
    DisplayPower m_power;
    DisplayPowerService m_powerService{&m_power};
    LockSupervisor m_supervisor;
    ScreenSaver m_screenSaver;
    Logind m_logind;
    QList<QPointer<layeroverlay>> m_dim;
    bool m_sleepLockPending = false;
};

#endif // LOCKER_H
