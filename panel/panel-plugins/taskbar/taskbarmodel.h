// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARMODEL_H
#define TASKBARMODEL_H

#include <QFileSystemWatcher>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QObject>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QTimer>

#include <qt6xdg/XdgDesktopFile>

class AppIndex;
class TaskbarWindow;

// Pins and open windows keyed by app, shared by every taskbar instance.
// A key is a desktop ID, the path of a pinned .desktop file, or "app:" + app_id
// for windows that match neither.
class TaskbarModel : public QObject
{
    Q_OBJECT

public:
    struct Window
    {
        TaskbarWindow *window = nullptr;
        QString appId;
        QString key;
        bool activated = false;
        quint64 lastUsed = 0; // higher is more recent; 0 if never activated
    };

    explicit TaskbarModel(AppIndex *apps, QObject *parent = nullptr);

    // Not owned. Appears once ready, and is dropped when closed or destroyed.
    void addWindow(TaskbarWindow *window);
    // Ready windows, in the order they opened unless moved.
    const QList<Window> &windows() const { return m_windows; }

    // Pins, then unpinned apps in the order they opened. Leaves out pins whose
    // app is missing; those stay in the config.
    QStringList appKeys() const;
    // Every open app, pinned or not, in the order they opened.
    const QStringList &openKeys() const { return m_openOrder; }
    bool isPinned(const QString &key) const { return m_pins.contains(key); }
    // The key a window with this app_id gets.
    QString keyForAppId(const QString &appId) const;
    // Invalid for unmatched windows and missing pins.
    XdgDesktopFile desktopFile(const QString &key) const;
    QIcon icon(const QString &key) const;

    // Desktop ID or absolute .desktop path; false if there is no such app.
    bool pin(const QString &app);
    // Same, but also moves an app that's already pinned. At the end if `before` isn't pinned.
    bool pinBefore(const QString &app, const QString &before);
    bool canPin(const QString &app) const { return !resolvePin(app).isEmpty(); }
    void unpin(const QString &key);
    // Moves an app to target's place; no-op unless both are pinned or both unpinned.
    void moveApp(const QString &key, const QString &target);
    // Same for the order of openKeys() and windows(), which aren't saved.
    void moveOpenApp(const QString &key, const QString &target);
    void moveWindow(TaskbarWindow *window, TaskbarWindow *target);

public slots:
    // Also runs by itself when Taskbar.conf changes on disk.
    void reloadPins();

signals:
    void changed();
    // Pins or installed apps changed, so keyForAppId() may answer differently.
    void appsChanged();

private:
    void updateWindow(TaskbarWindow *window);
    void removeWindow(TaskbarWindow *window);
    void regroup();
    QString resolvePin(const QString &app) const;
    QStringList readPins();
    void savePins(const QStringList &pins);
    void applyPins(const QStringList &pins);

    AppIndex *m_apps;
    QSettings m_settings;
    QFileSystemWatcher m_watcher;
    QTimer m_reloadTimer;

    QStringList m_pins;
    QHash<QString, XdgDesktopFile> m_pathPins; // loadable path pins only
    QList<Window> m_windows;
    QStringList m_openOrder; // keys of all open apps, pinned or not
    quint64 m_useCount = 0;
};

#endif // TASKBARMODEL_H
