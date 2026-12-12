// SPDX-License-Identifier: LGPL-3.0-or-later

#include "displays.h"

#include "confirmcards.h"
#include "forestbus.h"
#include "hotkeyconfig.h"
#include "layoutedit.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QSettings>
#include <QTimer>
#include <QUuid>

#include <algorithm>

Displays::~Displays(){
    if (manager)
        manager->release();
}

void Displays::setup(){
    if (!QDBusConnection::sessionBus().registerObject(QLatin1String(forestbus::displays.path), this,
            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals))
        qCritical() << "Failed to register" << forestbus::displays.path << "on DBus:" << QDBusConnection::sessionBus().lastError().message();

    profiles.load();

    manager = new OutputManager(this);
    connect(manager, &OutputManager::stateChanged, this, &Displays::onStateChanged);
    hotplugDebounce.setSingleShot(true);
    hotplugDebounce.setInterval(3000);
    connect(&hotplugDebounce, &QTimer::timeout, this, &Displays::onHotplugSettled);
    watchDisplayPower();

    revertTimer.setSingleShot(true);
    connect(&revertTimer, &QTimer::timeout, this, &Displays::revertLayout);
    cards = new ConfirmCards(this);
    connect(cards, &ConfirmCards::keep, this, &Displays::keepLayout);
    connect(cards, &ConfirmCards::revert, this, &Displays::revertLayout);
    identifyCards = new IdentifyCards(this);

    QTimer::singleShot(5000, this, [this](){
        if (!manager->isReady())
            qWarning() << "Displays: compositor doesn't support wlr-output-management, display profiles disabled";
    });
}

void Displays::onStateChanged(){
    const QList<QString> keys = outputs::identityKeys(manager->state()).values();
    const QSet<QString> connected(keys.begin(), keys.end());
    // Our own applies also end in `done`; only a changed output set is a hotplug.
    if (started && connected == connectedKeys){
        syncActive();
        return;
    }
    connectedKeys = connected;

    if (!started){
        started = true;
        settledKeys = connected;
        autoPick();
    }
    else {
        hotplugDebounce.start();
    }
}

void Displays::onHotplugSettled(){
    if (displaysOff){
        qInfo() << "Displays: outputs changed while blanked, waiting for the wake";
        return;
    }
    // Back to the same monitors: Biome usually restores the reconnected one, but not every compositor does.
    if (connectedKeys == settledKeys){
        const DisplayProfile *active = pending || applying ? nullptr : profiles.find(profiles.active());
        if (active && DisplayProfiles::matches(*active, manager->state()) && !isLive(*active)){
            qInfo() << "Displays: outputs reconnected off the saved layout, re-applying" << active->name;
            apply(*active);
            return;
        }
        qInfo() << "Displays: outputs reconnected, keeping the layout";
        syncActive();
        return;
    }
    settledKeys = connectedKeys;
    autoPick();
}

void Displays::watchDisplayPower(){
    QDBusConnection bus = QDBusConnection::sessionBus();
    // Subscribe before querying so a change in between isn't missed.
    forestbus::connectSignal(forestbus::display_power, QStringLiteral("DisplaysOffChanged"),
                             this, SLOT(setDisplaysOff(bool)));

    auto query = [this](){
        auto *watcher = new QDBusPendingCallWatcher(
            forestbus::callAsync(forestbus::display_power, QStringLiteral("DisplaysOff")), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *watcher){
            const QDBusPendingReply<bool> reply = *watcher;
            if (reply.isValid())
                setDisplaysOff(reply.value());
            watcher->deleteLater();
        });
    };
    displayPowerWatcher.setConnection(bus);
    displayPowerWatcher.addWatchedService(QLatin1String(forestbus::display_power.service));
    connect(&displayPowerWatcher, &QDBusServiceWatcher::serviceRegistered, this, query);
    connect(&displayPowerWatcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](){ setDisplaysOff(false); });
    query();
}

void Displays::setDisplaysOff(bool off){
    if (off == displaysOff)
        return;
    displaysOff = off;
    // Debounced in case the wake lands mid-bounce.
    if (!off && started && connectedKeys != settledKeys)
        hotplugDebounce.start();
}

void Displays::autoPick(){
    // Left by a daemon that stopped mid-confirm; Biome has persisted the unconfirmed layout.
    const QString leftover = pending ? QString() : profiles.pendingRevert();
    if (!leftover.isEmpty()){
        profiles.setPendingRevert(QString());
        profiles.save();
    }

    const QList<DisplayProfile> matches = profiles.matching(manager->state());
    OutputLayout layout;
    QString primary;
    if (!matches.isEmpty()){
        apply(matches.first());
    }
    else if (pending){
        qInfo() << "Displays: outputs changed during a pending confirmation, reverting";
        revertLayout();
    }
    else if (outputs::layoutFromJson(leftover, &layout, &primary)){
        qInfo() << "Displays: restoring the layout from before an unconfirmed change";
        restore(layout, primary);
    }
    else {
        qInfo() << "Displays: no profile matches the connected outputs, leaving the layout alone";
        syncActive();
    }
}

void Displays::apply(const DisplayProfile &profile){
    // A saved profile replaces an unconfirmed edit; nothing to revert to.
    if (pending){
        endConfirm();
        emit layoutReverted();
    }

    const OutputLayout layout = DisplayProfiles::resolve(profile, manager->state());
    if (outputs::layoutMatchesState(layout, manager->state())){
        qInfo() << "Displays: profile" << profile.name << "is already the live layout";
        markActive(profile.id);
        return;
    }

    qInfo() << "Displays: applying profile" << profile.name;
    applying++;
    manager->apply(layout, [this, id = profile.id](OutputManager::Result result){
        applying--;
        if (result == OutputManager::Succeeded) markActive(id);
        else syncActive();
    });
}

void Displays::markActive(const QString &id){
    DisplayProfile *profile = profiles.find(id);
    if (!profile) return; // deleted while applying

    profile->lastUsed = QDateTime::currentDateTime();
    const bool changed = profiles.active() != id;
    profiles.setActive(id);
    profiles.save();

    const OutputLayout resolved = DisplayProfiles::resolve(*profile, manager->state());
    const QString primary = DisplayProfiles::resolvePrimary(*profile, resolved);
    setPrimary(!primary.isEmpty() ? primary : outputs::topLeft(resolved));

    if (changed) emit activeProfileChanged(id);
}

void Displays::syncActive(){
    if (pending || applying || !manager->isReady()) return;
    const DisplayProfile *current = profiles.find(profiles.active());
    if (current && isLive(*current)) return;

    for (const DisplayProfile &profile : profiles.matching(manager->state())){
        if (isLive(profile)){
            markActive(profile.id);
            return;
        }
    }
    if (!profiles.active().isEmpty()){
        profiles.setActive(QString());
        profiles.save();
        emit activeProfileChanged(QString());
    }
}

bool Displays::isLive(const DisplayProfile &profile) const{
    const OutputState &state = manager->state();
    if (!DisplayProfiles::matches(profile, state)) return false;
    const OutputLayout resolved = DisplayProfiles::resolve(profile, state);
    if (!outputs::layoutMatchesState(resolved, state)) return false;
    return profile.primary.isEmpty() || DisplayProfiles::resolvePrimary(profile, resolved) == currentPrimary();
}

void Displays::setPrimary(const QString &name){
    if (outputs::savePrimary(name)) emit primaryChanged(name);
}

QString Displays::currentPrimary(){
    return outputs::savedPrimary();
}

void Displays::applyProfile(const QString &id){
    const DisplayProfile *profile = profiles.find(id);
    if (!profile){
        qWarning() << "Displays: applyProfile: no profile" << id;
        return;
    }
    if (!manager->isReady() || !DisplayProfiles::matches(*profile, manager->state())){
        qWarning() << "Displays: applyProfile: profile" << profile->name << "doesn't match the connected outputs";
        return;
    }
    apply(*profile);
}

void Displays::nextProfile(){
    if (!manager->isReady()) return;
    const QList<DisplayProfile> matches = DisplayProfiles::sortedByName(profiles.matching(manager->state()));
    if (matches.isEmpty()){
        qInfo() << "Displays: nextProfile: no profile matches the connected outputs";
        return;
    }

    int index = 0;
    for (int i = 0; i < matches.size(); i++){
        if (matches[i].id == profiles.active()){
            index = (i + 1) % matches.size();
            break;
        }
    }
    apply(matches[index]);
}

bool Displays::parseLayout(const QString &json, const char *caller, OutputLayout *layout, QString *primary) const{
    if (!manager->isReady()){
        qWarning() << "Displays:" << caller << "- no output state";
        return false;
    }
    const OutputState &state = manager->state();

    OutputLayout requested;
    if (!outputs::layoutFromJson(json, &requested, primary)){
        qWarning() << "Displays:" << caller << "- unparsable layout" << json;
        return false;
    }

    // Complete it: every connected head, keys from the live state, unmentioned heads disabled.
    const QHash<QString, QString> keys = outputs::identityKeys(state);
    for (const OutputConfig &config : std::as_const(requested)){
        if (!keys.contains(config.connector)){
            qWarning() << "Displays:" << caller << "- unknown connector" << config.connector;
            return false;
        }
    }
    layout->clear();
    for (OutputConfig config : outputs::currentLayout(state)){
        if (const OutputConfig *it = outputs::find(requested, config.connector)) config = *it;
        else config.enabled = false;
        config.key = keys[config.connector];
        *layout << config;
    }

    if (!outputs::isConnected(*layout)){
        qWarning() << "Displays:" << caller << "- no enabled output, or a gap between outputs";
        return false;
    }

    if (!outputs::isEnabled(*layout, *primary))
        *primary = outputs::isEnabled(*layout, currentPrimary()) ? currentPrimary() : outputs::topLeft(*layout);
    return true;
}

bool Displays::applyLayout(const QString &json){
    OutputLayout layout;
    QString primary;
    if (!parseLayout(json, "applyLayout", &layout, &primary)) return false;
    const OutputState &state = manager->state();

    // A primary-only change needs no modeset.
    if (!pending && outputs::layoutMatchesState(layout, state)){
        qInfo() << "Displays: setting the primary display to" << primary;
        setPrimary(primary);
        syncActive();
        emit layoutKept();
        return true;
    }

    // Against the original layout, so a follow-up edit can't skip confirming the first.
    const OutputLayout before = pending ? revertTarget : outputs::currentLayout(state);
    const QString beforePrimary = pending ? revertPrimary : currentPrimary();
    qInfo() << "Displays: applying edited layout";
    applying++;
    manager->apply(layout, [this, before, beforePrimary, layout, primary](OutputManager::Result result){
        applying--;
        if (result != OutputManager::Succeeded){
            syncActive();
            emit applyFailed();
            return;
        }
        setPrimary(primary);
        if (outputs::needsConfirm(before, layout)){
            startConfirm(before, beforePrimary, layout);
        }
        else {
            if (pending) endConfirm();
            syncActive();
            emit layoutKept();
        }
    });
    return true;
}

void Displays::startConfirm(const OutputLayout &revertTo, const QString &revertPrimary, const OutputLayout &applied){
    revertTarget = revertTo;
    this->revertPrimary = revertPrimary;
    pending = true;
    revertTimer.start(kConfirmSeconds * 1000);
    revertDeadline = QDeadlineTimer(kConfirmSeconds * 1000);
    profiles.setPendingRevert(outputs::layoutToJson(revertTo, revertPrimary));
    profiles.save();

    QStringList enabled;
    for (const OutputConfig &config : applied)
        if (config.enabled) enabled << config.connector;
    cards->show(enabled, revertDeadline);
    emit confirmPending();
}

void Displays::endConfirm(){
    pending = false;
    revertTimer.stop();
    cards->hide();
    profiles.setPendingRevert(QString());
    profiles.save();
}

void Displays::keepLayout(){
    if (!pending) return;
    endConfirm();
    qInfo() << "Displays: kept the new layout";
    syncActive();
    emit layoutKept();
}

void Displays::revertLayout(){
    if (!pending) return;
    endConfirm();
    qInfo() << "Displays: reverting to the previous layout";
    restore(revertTarget, revertPrimary);
}

void Displays::restore(const OutputLayout &target, const QString &primary){
    // Mapped onto the live heads: outputs may have come or gone since `target`.
    OutputLayout layout = outputs::currentLayout(manager->state());
    for (OutputConfig &config : layout)
        if (const OutputConfig *saved = outputs::find(target, config.connector)) config = *saved;
    if (!outputs::isConnected(layout)) layout = layoutedit::attach(layout, primary);

    applying++;
    manager->apply(layout, [this, primary](OutputManager::Result result){
        applying--;
        // Failure here (e.g. cancelled by a hotplug) is left to auto-pick.
        if (result == OutputManager::Succeeded) setPrimary(primary);
        else qWarning() << "Displays: revert failed";
        syncActive();
        emit layoutReverted();
    });
}

bool Displays::saveProfile(const QString &id, const QString &json){
    DisplayProfile *profile = profiles.find(id);
    if (!profile){
        qWarning() << "Displays: saveProfile: no profile" << id;
        return false;
    }
    OutputLayout layout;
    QString primary;
    if (!parseLayout(json, "saveProfile", &layout, &primary)) return false;

    profile->outputs = layout;
    profile->primary = std::move(primary);
    profiles.save();
    qInfo() << "Displays: saved profile" << profile->name;
    emit profilesChanged();
    syncActive();
    return true;
}

QString Displays::saveProfileAs(const QString &name, const QString &json){
    DisplayProfile profile;
    if (!parseLayout(json, "saveProfileAs", &profile.outputs, &profile.primary)) return QString();
    profile.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    profile.name = name.trimmed().isEmpty() ? DisplayProfiles::defaultName(profile.outputs) : name.trimmed();

    profiles.add(profile);
    profiles.save();
    qInfo() << "Displays: created profile" << profile.name << profile.id;
    emit profilesChanged();
    syncActive();
    return profile.id;
}

bool Displays::renameProfile(const QString &id, const QString &name){
    DisplayProfile *profile = profiles.find(id);
    if (!profile || name.trimmed().isEmpty()){
        qWarning() << "Displays: renameProfile: no profile" << id << "or empty name";
        return false;
    }
    const QString oldName = profile->name;
    profile->name = name.trimmed();
    profiles.save();
    emit profilesChanged();
    updateProfileHotkeys(id, oldName, profile->name);
    return true;
}

void Displays::deleteProfile(const QString &id){
    if (!profiles.find(id)){
        qWarning() << "Displays: deleteProfile: no profile" << id;
        return;
    }
    const bool wasActive = profiles.active() == id;
    const QString name = profiles.find(id)->name;
    qInfo() << "Displays: deleting profile" << name;
    profiles.remove(id);
    profiles.save();
    emit profilesChanged();
    updateProfileHotkeys(id, name);
    if (wasActive) emit activeProfileChanged(QString());
    syncActive(); // an identical profile may now be the active one
}

void Displays::updateProfileHotkeys(const QString &id, const QString &oldName, const QString &newName){
    const DBusHotkeyAction target = hotkeyconfig::displayProfileAction(id);
    QSettings settings("Forest", "Forest");
    QList<HotkeyEntry> entries = hotkeyconfig::readHotkeys(settings);
    bool changed = false;
    for (auto it = entries.begin(); it != entries.end(); ){
        const auto action = hotkeyconfig::parseDBusAction(it->action);
        if (!action || !action->sameTarget(target)){
            ++it;
            continue;
        }
        if (newName.isEmpty()){
            it = entries.erase(it);
            changed = true;
            continue;
        }
        if (it->description == hotkeyconfig::displayProfileDescription(oldName)){
            it->description = hotkeyconfig::displayProfileDescription(newName);
            changed = true;
        }
        ++it;
    }
    if (changed){
        hotkeyconfig::writeHotkeys(settings, entries);
        settings.sync();
        emit hotkeysChanged();
    }
}

void Displays::identify(){
    if (!manager->isReady()) return;
    QHash<QString, QString> labels;
    for (const OutputHeadInfo &head : manager->state().heads){
        if (!head.enabled) continue;
        labels[head.name] = outputs::headLabel(head);
    }
    identifyCards->show(labels);
}
