// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef LAUNCHERENTRIES_H
#define LAUNCHERENTRIES_H

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusServiceWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>

class TaskbarModel;

// What an app's button shows of its com.canonical.Unity.LauncherEntry state.
struct LauncherState
{
    int count = 0;     // 0: no badge
    int progress = -1; // percent; -1: no bar
    bool urgent = false;
};

// Apps' counts, progress and urgency, broadcast on the session bus and merged by
// taskbar key. A sender's state lasts until it leaves the bus.
class LauncherEntries : public QObject
{
    Q_OBJECT

public:
    explicit LauncherEntries(const QDBusConnection &bus, QObject *parent = nullptr);

    // Maps desktop IDs to keys; state for them stays empty without one.
    void setModel(TaskbarModel *model);
    LauncherState state(const QString &key) const;

    // com.canonical.Unity: some apps only report while it has an owner. Queues
    // for it if it's taken; updates arrive either way.
    void acquireName();
    void releaseName();

signals:
    void changed();

private slots:
    void onUpdate(const QDBusMessage &message);

private:
    struct Entry
    {
        QString key;
        qint64 count = 0;
        double progress = 0;
        bool countVisible = false;
        bool progressVisible = false;
        bool urgent = false;
        quint64 progressUpdate = 0; // higher is more recent

        bool operator==(const Entry &o) const
        {
            return key == o.key && count == o.count && progress == o.progress && countVisible == o.countVisible
                && progressVisible == o.progressVisible && urgent == o.urgent && progressUpdate == o.progressUpdate;
        }
    };

    void resolve();
    QString keyFor(const QString &appId) const;
    void watch(const QString &sender);
    void removeSender(const QString &sender);

    QDBusConnection m_bus;
    QDBusServiceWatcher m_watcher;
    QPointer<TaskbarModel> m_model;
    QHash<QString, QHash<QString, Entry>> m_senders; // sender -> desktop ID, no suffix
    quint64 m_updates = 0;
};

#endif // LAUNCHERENTRIES_H
