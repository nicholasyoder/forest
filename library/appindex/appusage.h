// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef APPUSAGE_H
#define APPUSAGE_H

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

// How often and how recently apps were launched, by desktop file ID. Scores
// halve every two weeks. Saved to $XDG_STATE_HOME/forest/app-usage; share one
// instance per process, since a second one would overwrite its changes.
class AppUsage : public QObject
{
    Q_OBJECT

public:
    explicit AppUsage(QObject *parent = nullptr);
    explicit AppUsage(const QString &path, QObject *parent = nullptr);
    ~AppUsage() override;

    // Orders apps by current score without needing the time; -infinity if never used.
    double rank(const QString &id) const;
    bool contains(const QString &id) const { return m_entries.contains(id); }

    void recordLaunch(const QString &id, const QDateTime &when = QDateTime::currentDateTimeUtc());
    // Replaces id's score.
    void setScore(const QString &id, double score, const QDateTime &when = QDateTime::currentDateTimeUtc());
    // Forgets long-unused apps missing from installed.
    void prune(const QSet<QString> &installed, const QDateTime &now = QDateTime::currentDateTimeUtc());

    // Writes pending changes now instead of within a few seconds; false on failure.
    bool flush();

private:
    struct Entry
    {
        double score = 0;
        qint64 last = 0; // seconds since the epoch
        double rank = 0;
    };

    void load();
    void set(const QString &id, double score, qint64 last);
    void changed();

    QString m_path;
    QHash<QString, Entry> m_entries;
    QTimer m_saveTimer;
    bool m_dirty = false;
};

#endif // APPUSAGE_H
