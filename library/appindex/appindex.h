// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef APPINDEX_H
#define APPINDEX_H

#include <QFileSystemWatcher>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <qt6xdg/XdgDesktopFile>

struct AppEntry
{
    QString id;             // desktop file ID, e.g. "org.kde.kate.desktop"
    QString name;           // localized
    QString command;        // see appindex::commandName()
    QString startupWmClass;
    QString label;          // tells visible apps with the same name apart; usually empty
    bool visible = false;   // belongs in menus (NoDisplay, OnlyShowIn, TryExec, ...)
    XdgDesktopFile file;    // implicitly shared
};

// Installed applications, one entry per desktop file ID. Loaded on first use,
// then kept current by watching the applications directories. The panel host
// owns the instance; applets get it from PanelAppletContext.
class AppIndex : public QObject
{
    Q_OBJECT

public:
    explicit AppIndex(QObject *parent = nullptr);
    // dirs: applications directories, highest precedence first.
    explicit AppIndex(const QStringList &dirs, QObject *parent = nullptr);

    // Sorted by name; includes entries that aren't visible.
    const QList<AppEntry> &apps();
    // Null if unknown; valid until changed().
    const AppEntry *app(const QString &id);

    // Desktop file ID for a window's app_id, or empty.
    QString findDesktopId(const QString &appId);
    QIcon iconForAppId(const QString &appId);

signals:
    void changed();

private slots:
    void onDirectoryChanged(const QString &path);
    void retryWatches();
    void reload();

private:
    void load();
    void labelDuplicateNames();
    void scanDir(const QString &dir, QSet<QString> &visited, QStringList &files);
    void watch(const QStringList &paths);

    QStringList m_dirs;
    bool m_loaded = false;
    QList<AppEntry> m_apps;
    QHash<QString, qsizetype> m_byId;

    QFileSystemWatcher m_watcher;
    QHash<QString, QString> m_missingDirs; // missing dir -> its watched ancestor
    QSet<QString> m_scannedDirs;           // canonical
    QStringList m_unwatched;               // paths the watcher rejected
    QTimer m_reloadTimer;
    QTimer m_retryTimer;
};

#endif // APPINDEX_H
