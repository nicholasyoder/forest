// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef DISPLAYS_H
#define DISPLAYS_H

#include <QDBusServiceWatcher>
#include <QDeadlineTimer>
#include <QObject>
#include <QSet>
#include <QTimer>

#include "outputmanager.h"
#include "displayprofiles.h"
#include "miscutills/miscutills.h"

class ConfirmCards;
class IdentifyCards;

// Display profile daemon: auto-picks a profile at startup and on hotplug,
// applies layouts and profiles, and saves profiles for D-Bus callers (hotkeys,
// the Displays settings page). The active profile is whichever equals the live
// layout, if any.
class Displays : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.displays")

public:
    void setup();

public slots:
    // Ignored (logged) if the profile doesn't match the connected outputs.
    Q_SCRIPTABLE void applyProfile(const QString &id);
    // Cycles the matching profiles, by name.
    Q_SCRIPTABLE void nextProfile();
    // Applies a layout (layoutToJson), after confirmation if it can leave a
    // screen dark. Saves nothing. False if refused.
    Q_SCRIPTABLE bool applyLayout(const QString &json);
    Q_SCRIPTABLE void keepLayout();
    Q_SCRIPTABLE void revertLayout();
    // Neither applies anything. False / empty if refused.
    Q_SCRIPTABLE bool saveProfile(const QString &id, const QString &json);
    Q_SCRIPTABLE QString saveProfileAs(const QString &name, const QString &json);
    Q_SCRIPTABLE bool renameProfile(const QString &id, const QString &name);
    Q_SCRIPTABLE void deleteProfile(const QString &id);
    // Shows each enabled output's name on its screen for a few seconds.
    Q_SCRIPTABLE void identify();

signals:
    Q_SCRIPTABLE void profilesChanged();
    Q_SCRIPTABLE void activeProfileChanged(const QString &id);
    Q_SCRIPTABLE void primaryChanged(const QString &name);
    Q_SCRIPTABLE void confirmPending();
    Q_SCRIPTABLE void layoutKept();
    Q_SCRIPTABLE void layoutReverted();
    Q_SCRIPTABLE void applyFailed();
    // Forest.conf [hotkeys] changed (profile renamed or deleted).
    Q_SCRIPTABLE void hotkeysChanged();

private slots:
    // From forest-locker's org.forest.DisplayPower; absent = on.
    void setDisplaysOff(bool off);

private:
    void onStateChanged();
    void onHotplugSettled();
    void watchDisplayPower();
    void autoPick();
    void apply(const DisplayProfile &profile);
    void markActive(const QString &id);
    // Re-derives the active profile from the live layout.
    void syncActive();
    bool isLive(const DisplayProfile &profile) const;
    // Completes a D-Bus layout against the live heads. False if unusable.
    bool parseLayout(const QString &json, const char *caller, OutputLayout *layout, QString *primary) const;
    void setPrimary(const QString &name);
    // Removes the [hotkeys] entries that apply profile `id`, or renames them
    // when `newName` is set (only descriptions still at the default).
    void updateProfileHotkeys(const QString &id, const QString &oldName, const QString &newName = QString());
    // Applies `target` (connectors may have changed since) and `primary`; emits layoutReverted.
    void restore(const OutputLayout &target, const QString &primary);
    void startConfirm(const OutputLayout &revertTo, const QString &revertPrimary, const OutputLayout &applied);
    // Clears a pending confirmation without reverting.
    void endConfirm();
    static QString currentPrimary();

    static constexpr int kConfirmSeconds = 15;

    OutputManager *manager = nullptr;
    DisplayProfiles profiles;
    QSet<QString> connectedKeys;
    QSet<QString> settledKeys; // connected set as of the last auto-pick
    bool started = false;
    int applying = 0; // applies in flight; the live layout is in flux
    // Some DP monitors drop off for ~1 s when powered off; that mustn't count as a hotplug.
    RunOnce hotplugDebounce{3000};
    // An apply wakes blanked outputs, so auto-picks wait for the wake.
    bool displaysOff = false;
    QDBusServiceWatcher displayPowerWatcher;

    bool pending = false;
    OutputLayout revertTarget; // live layout before the first unconfirmed apply
    QString revertPrimary;
    QTimer revertTimer;
    QDeadlineTimer revertDeadline;
    ConfirmCards *cards = nullptr;
    IdentifyCards *identifyCards = nullptr;
};

#endif // DISPLAYS_H
