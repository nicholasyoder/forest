// SPDX-License-Identifier: LGPL-3.0-or-later
//
// Async client for org.freedesktop.portal.GlobalShortcuts. Each request
// replies later via org.freedesktop.portal.Request::Response.

#ifndef GLOBALSHORTCUTSPORTAL_H
#define GLOBALSHORTCUTSPORTAL_H

#include "hotkey.h"

#include <QtDBus>

#include <functional>

class GlobalShortcutsPortal : public QObject
{
    Q_OBJECT

public:
    explicit GlobalShortcutsPortal(QObject *parent = nullptr);

    void createSession(std::function<void(bool ok)> onReady);
    // `unbound` lists the ids that ended up with no trigger (refused or already taken).
    void bindShortcuts(const QList<globalhotkey *> &hotkeys,
        std::function<void(bool ok, const QStringList &unbound)> onDone);
    // onClosed runs once the Close call returns, whatever its result.
    void closeSession(std::function<void()> onClosed);

signals:
    void shortcutActivated(QString id, QString activationToken);
    void shortcutDeactivated(QString id);
    // The portal closed our session or went away; in-flight requests fail first.
    void sessionLost();
    void portalAvailable();

private slots:
    void handleActivated(const QDBusObjectPath &session_handle, const QString &shortcut_id,
        qulonglong timestamp, const QVariantMap &options);
    void handleDeactivated(const QDBusObjectPath &session_handle, const QString &shortcut_id,
        qulonglong timestamp, const QVariantMap &options);
    void handleClosed(const QVariantMap &details);

private:
    // Subscribes to the Request's Response *before* sending `call`: the
    // Response can otherwise arrive before the match rule exists.
    void sendRequest(const QDBusMessage &call, const QString &handleToken,
        std::function<void(bool ok, const QVariantMap &results)> then);

    // Also moves the Session::Closed subscription to the new handle.
    void setSessionHandle(const QDBusObjectPath &handle);
    void sendCreateSession(std::function<void(bool ok)> onReady);

    QDBusObjectPath m_sessionHandle;
    bool m_appIdRegistered = false;
    quint64 m_portalGen = 0;
};

#endif // GLOBALSHORTCUTSPORTAL_H
