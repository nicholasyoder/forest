// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CRASHRECOVERY_H
#define CRASHRECOVERY_H

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantMap>

class QProcess;
class notify;

// Claims Biome's post-crash incident marker atomically once the session is unlocked
// and shows a recovery notification linking to session logs and forest-report.
class CrashRecovery : public QObject
{
    Q_OBJECT

public:
    explicit CrashRecovery(notify *notifier, QObject *parent = nullptr);
    ~CrashRecovery() override = default;

    void setup();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onLogindPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated);
    void onLogindUnlock();
    void onScreenSaverActiveChanged(bool active);
    void onActivationToken(uint id, const QString &token);
    void onActionInvoked(uint id, const QString &actionKey);
    void onNotificationClosed(uint id, uint reason);

private:
    void queryLogindState();
    void queryScreenSaverState();
    void scheduleCheck();
    bool isSessionLocked() const;
    void tryClaimAndNotify();
    void openLogs(const QString &token);
    void createReport();
    void openWithToken(const QString &target, const QString &token);

    notify *m_notify = nullptr;
    QFileSystemWatcher m_runtimeWatcher;
    QTimer m_checkTimer;

    QString m_runtimeDir;
    QString m_waylandDisplay;
    QByteArray m_sessionId;
    QString m_logindSessionPath;

    bool m_startupHeld = false;
    bool m_logindChecked = false;
    bool m_logindLocked = false;
    bool m_screenSaverChecked = false;
    bool m_screenSaverLocked = false;

    uint m_crashNotifId = 0;
    uint m_reportNotifId = 0;
    QString m_lastReportDir;
    QHash<uint, QString> m_activationTokens;
    QPointer<QProcess> m_reportProc;
};

#endif // CRASHRECOVERY_H
