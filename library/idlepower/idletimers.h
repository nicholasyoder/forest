// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef IDLETIMERS_H
#define IDLETIMERS_H

#include <QList>
#include <QObject>

class IdleNotifier;
class IdleNotification;

// ext-idle-notify-v1: one notification per caller-chosen timer id.
class IdleTimers : public QObject {
    Q_OBJECT
public:
    explicit IdleTimers(QObject *parent = nullptr);
    ~IdleTimers() override;

    // False if the compositor lacks ext-idle-notify-v1.
    bool isValid() const;
    // 0 removes the timer. An unchanged timeout keeps the running timer.
    void setTimeout(int id, int timeoutMs);
    void clear();

signals:
    void idled(int id);
    void resumed();

private:
    void remove(IdleNotification *notification);

    IdleNotifier *m_notifier;
    QList<IdleNotification *> m_notifications;

    friend class IdleNotification;
};

#endif // IDLETIMERS_H
