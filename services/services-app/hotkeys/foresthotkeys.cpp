// SPDX-License-Identifier: LGPL-3.0-or-later

#include "foresthotkeys.h"
#include "forestbus.h"

namespace {
constexpr int kMinRetryMs = 1000;
constexpr int kMaxRetryMs = 30000;
}

foresthotkeys::foresthotkeys(){
}

foresthotkeys::~foresthotkeys(){
    qDeleteAll(hotkeylist);
}

void foresthotkeys::setup(){
    if (!QDBusConnection::sessionBus().registerObject(QLatin1String(forestbus::hotkeys.path), this, QDBusConnection::ExportScriptableSlots))
        qCritical() << "Failed to register" << forestbus::hotkeys.path << "on DBus:" << QDBusConnection::sessionBus().lastError().message();

    retryDelayMs = kMinRetryMs;
    retryTimer.setSingleShot(true);
    connect(&retryTimer, &QTimer::timeout, this, &foresthotkeys::reconcile);

    pauserWatcher = new QDBusServiceWatcher(QString(), QDBusConnection::sessionBus(),
        QDBusServiceWatcher::WatchForUnregistration, this);
    connect(pauserWatcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &name) {
        qWarning() << "foresthotkeys:" << name << "exited while hotkeys were paused, resuming";
        pausers.remove(name);
        pauserWatcher->removeWatchedService(name);
        reconcile();
    });

    portal = new GlobalShortcutsPortal(this);
    connect(portal, &GlobalShortcutsPortal::shortcutActivated, this, &foresthotkeys::dispatch);
    connect(portal, &GlobalShortcutsPortal::shortcutDeactivated, this, &foresthotkeys::dispatchRelease);
    connect(portal, &GlobalShortcutsPortal::sessionLost, this, [this]() {
        releaseAll();
        sessionOpen = false;
        retryNow();
    });
    connect(portal, &GlobalShortcutsPortal::portalAvailable, this, &foresthotkeys::retryNow);
    // Biome doesn't send Deactivated for a key held through a lock; stop repeats.
    QDBusConnection::systemBus().connect(QStringLiteral("org.freedesktop.login1"), QString(),
        QStringLiteral("org.freedesktop.login1.Session"), QStringLiteral("Lock"), this, SLOT(releaseAll()));
    reconcile();
}

void foresthotkeys::dispatch(QString id, QString activationToken){
    if (!pausers.isEmpty()) return;
    for (globalhotkey *item : hotkeylist) {
        if (item->id() == id) {
            item->press(activationToken);
            return;
        }
    }
}

void foresthotkeys::dispatchRelease(QString id){
    for (globalhotkey *item : hotkeylist) {
        if (item->id() == id) {
            item->release();
            return;
        }
    }
}

void foresthotkeys::releaseAll(){
    for (globalhotkey *item : hotkeylist) item->release();
}

// Closes the session rather than just muting dispatch: Biome keeps swallowing
// bound keys otherwise, and hotkey capture in settings needs them.
void foresthotkeys::pauseHotkeys(){
    const QString caller = calledFromDBus() ? message().service() : QString();
    pausers.insert(caller);
    if (!caller.isEmpty()) pauserWatcher->addWatchedService(caller);
    reconcile();
}

void foresthotkeys::resumeHotkeys(){
    const QString caller = calledFromDBus() ? message().service() : QString();
    pausers.remove(caller);
    if (!caller.isEmpty()) pauserWatcher->removeWatchedService(caller);
    reconcile();
}

QStringList foresthotkeys::unboundHotkeys(){
    return unboundIds;
}

void foresthotkeys::reloadhotkeys(){
    configChanged = true;
    reconcile();
}

void foresthotkeys::scheduleRetry(){
    qWarning() << "foresthotkeys: retrying in" << retryDelayMs << "ms";
    retryTimer.start(retryDelayMs);
    retryDelayMs = qMin(retryDelayMs * 2, kMaxRetryMs);
}

void foresthotkeys::retryNow(){
    retryTimer.stop();
    retryDelayMs = kMinRetryMs;
    reconcile();
}

void foresthotkeys::reconcile(){
    if (busy) return;

    const bool paused = !pausers.isEmpty();
    if (sessionOpen && (paused || configChanged)) {
        releaseAll();
        busy = true;
        portal->closeSession([this]() {
            sessionOpen = false;
            busy = false;
            reconcile();
        });
        return;
    }
    if (sessionOpen || paused || retryTimer.isActive()) return;

    busy = true;
    portal->createSession([this](bool ok) {
        if (!ok) {
            qCritical() << "foresthotkeys: failed to create a GlobalShortcuts portal session";
            busy = false;
            scheduleRetry();
            return;
        }
        sessionOpen = true;
        configChanged = false;
        loadhotkeys();
        portal->bindShortcuts(hotkeylist, [this](bool bound, const QStringList &unbound) {
            busy = false;
            unboundIds = unbound;
            if (!bound) {
                qCritical() << "foresthotkeys: BindShortcuts request failed";
                configChanged = true; // next attempt starts from a fresh session
                scheduleRetry();
                return;
            }
            retryDelayMs = kMinRetryMs;
            reconcile();
        });
    });
}

void foresthotkeys::loadhotkeys(){
    qDeleteAll(hotkeylist);
    hotkeylist.clear();

    QSettings settings("Forest","Forest");
    settings.beginGroup("hotkeys");

    foreach (QString hotkey, settings.childGroups()){
        settings.beginGroup(hotkey);

        const QString trigger = hotkeyconfig::readTrigger(settings);

        QString description = settings.value("description").toString();

        const QString action = settings.value("action").toString();
        globalhotkey *item;
        if (const auto dbusAction = hotkeyconfig::parseDBusAction(action)){
            item = new globalhotkey(hotkey, description, trigger, Type_Dbus);
            item->setDbusAction(*dbusAction);
        }
        else{
            item = new globalhotkey(hotkey, description, trigger, Type_Exec);
            item->setExecCommand(action);
        }
        if (settings.value(hotkeyconfig::kRepeatKey, false).toBool())
            item->setRepeatInterval(settings.value(hotkeyconfig::kRepeatIntervalKey,
                                                   hotkeyconfig::kDefaultRepeatIntervalMs).toInt());
        hotkeylist.append(item);
        settings.endGroup();
    }

    qInfo() << "Loaded" << hotkeylist.count() << "hotkeys";
}
