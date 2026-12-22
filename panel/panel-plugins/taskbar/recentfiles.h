// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef RECENTFILES_H
#define RECENTFILES_H

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

#include <qt6xdg/XdgDesktopFile>

class QIODevice;

// Read-only view of $XDG_DATA_HOME/recently-used.xbel, reparsed only when it changes.
class RecentFiles
{
public:
    // How an application that used a file recorded itself.
    struct App
    {
        QString name;
        QString command; // see appindex::commandName()
    };

    struct Bookmark
    {
        QString path;
        QDateTime used;
        QList<App> apps;
    };

    // Local, non-private bookmarks, newest first. Keeps what precedes a syntax error.
    static QList<Bookmark> parse(QIODevice *device);

    // Existing files the app used, newest first. Empty if it can't be given one.
    QStringList filesFor(const XdgDesktopFile &app, int limit = 10);

    // What to pass to startDetached() for path.
    static QString launchArgument(const XdgDesktopFile &app, const QString &path);

private:
    void load();

    QString m_path;
    QDateTime m_modified;
    qint64 m_size = -1;
    QList<Bookmark> m_bookmarks;
};

#endif // RECENTFILES_H
