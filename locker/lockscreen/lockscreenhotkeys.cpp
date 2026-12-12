// SPDX-License-Identifier: LGPL-3.0-or-later

#include "lockscreenhotkeys.h"

#include <QCoreApplication>
#include <QDebug>
#include <QEvent>
#include <QKeyEvent>
#include <QSettings>
#include <QTimer>

LockScreenHotkeys::LockScreenHotkeys(QObject *parent)
    : QObject(parent)
{
    load();
    if (!m_entries.isEmpty())
        qApp->installEventFilter(this);
}

LockScreenHotkeys::~LockScreenHotkeys()
{
    releaseAll();
    if (qApp)
        qApp->removeEventFilter(this);
}

void LockScreenHotkeys::load()
{
    QSettings settings("Forest", "Forest");
    for (const HotkeyEntry &cfg : hotkeyconfig::readHotkeys(settings)) {
        if (!cfg.allowOnLockscreen)
            continue;

        const std::optional<ParsedTrigger> parsed = hotkeyconfig::parseTrigger(cfg.trigger);
        if (cfg.action.isEmpty() || !parsed || parsed->keysym == 0
            || !hotkeyconfig::triggerRefusal(cfg.trigger).isEmpty()) {
            qWarning() << "lockscreen: skipping unusable lock-screen hotkey" << cfg.id << cfg.trigger;
            continue;
        }

        Entry entry;
        entry.id = cfg.id;
        entry.trigger = *parsed;
        if (auto dbus = hotkeyconfig::parseDBusAction(cfg.action))
            entry.dbusAction = std::move(dbus);
        else
            entry.command = cfg.action;
        if (cfg.repeat)
            entry.repeatIntervalMs = qMax(cfg.repeatInterval, 0);
        m_entries.append(std::move(entry));
    }
    qInfo() << "lockscreen: loaded" << m_entries.size() << "lock-screen hotkeys";
}

void LockScreenHotkeys::runEntry(const Entry &entry)
{
    if (entry.dbusAction)
        hotkeyconfig::executeDBusAction(*entry.dbusAction, entry.id, QString(), this);
    else
        hotkeyconfig::executeCommand(entry.command);
}

void LockScreenHotkeys::releaseKey(quint32 keyId)
{
    const auto it = m_held.find(keyId);
    if (it == m_held.end())
        return;
    delete it->repeatTimer;
    delete it->capTimer;
    m_held.erase(it);
}

void LockScreenHotkeys::releaseAll()
{
    for (const HeldKey &held : std::as_const(m_held)) {
        delete held.repeatTimer;
        delete held.capTimer;
    }
    m_held.clear();
}

bool LockScreenHotkeys::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::ApplicationDeactivate) {
        releaseAll();
        return false;
    }
    if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease)
        return false;
    // Filter once at the QWindow boundary before QWidgetWindow forwards to child widgets.
    if (!watched->isWindowType())
        return false;

    auto *keyEvent = static_cast<QKeyEvent *>(event);
    const quint32 keyId = keyEvent->nativeScanCode() ? keyEvent->nativeScanCode() : keyEvent->nativeVirtualKey();

    if (event->type() == QEvent::KeyPress) {
        if (keyEvent->isAutoRepeat())
            return m_held.contains(keyId);

        for (int i = 0; i < m_entries.size(); ++i) {
            const Entry &entry = m_entries.at(i);
            if (!hotkeyconfig::triggerMatches(entry.trigger, keyEvent->modifiers(), keyEvent->nativeVirtualKey()))
                continue;

            releaseKey(keyId);
            runEntry(entry);

            HeldKey held;
            if (entry.repeatIntervalMs > 0) {
                held.repeatTimer = new QTimer(this);
                held.repeatTimer->setInterval(entry.repeatIntervalMs);
                connect(held.repeatTimer, &QTimer::timeout, this, [this, i] { runEntry(m_entries.at(i)); });
                held.repeatTimer->start();

                // Stop repeating after the cap, keeping m_held intact so auto-repeats stay consumed.
                held.capTimer = new QTimer(this);
                held.capTimer->setSingleShot(true);
                held.capTimer->setInterval(hotkeyconfig::kMaxRepeatMs);
                connect(held.capTimer, &QTimer::timeout, held.repeatTimer, &QTimer::stop);
                held.capTimer->start();
            }
            m_held.insert(keyId, held);
            return true;
        }
        return false;
    }

    if (!m_held.contains(keyId))
        return false;
    if (!keyEvent->isAutoRepeat())
        releaseKey(keyId);
    return true;
}
