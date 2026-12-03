// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FORESTHOTKEYS_H
#define FORESTHOTKEYS_H

#include <QWidget>
#include <QDebug>
#include <QAbstractEventDispatcher>
#include <QLayout>
#include <QSet>
#include <QTimer>

#include "hotkey.h"
#include "globalshortcutsportal.h"

class foresthotkeys : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.hotkeys")

public:
    foresthotkeys();
    ~foresthotkeys();

    void setup();

public slots:
    Q_SCRIPTABLE void reloadhotkeys();
    Q_SCRIPTABLE void pauseHotkeys();
    Q_SCRIPTABLE void resumeHotkeys();
    // Ids (Forest.conf groups) the last bind left without a trigger.
    Q_SCRIPTABLE QStringList unboundHotkeys();

private slots:
    // A Deactivated can be lost with the session or a lock, so stop repeats explicitly.
    void releaseAll();
    void dispatch(QString id, QString activationToken);
    void dispatchRelease(QString id);

private:
    void loadhotkeys();
    // Drives the portal session towards the wanted state, one async step at a time.
    void reconcile();
    void scheduleRetry();
    void retryNow();

    GlobalShortcutsPortal *portal = nullptr;
    QList<globalhotkey*> hotkeylist;
    QStringList unboundIds;
    QTimer retryTimer;
    int retryDelayMs = 0;
    // Watches pausers so a crash mid-capture doesn't leave hotkeys off.
    QDBusServiceWatcher *pauserWatcher = nullptr;

    // Wanted state
    QSet<QString> pausers; // bus names of pauseHotkeys() callers
    bool configChanged = true;
    // Actual state
    bool sessionOpen = false;
    bool busy = false;
};

#endif // FORESTHOTKEYS_H
