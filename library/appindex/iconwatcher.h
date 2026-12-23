// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef ICONWATCHER_H
#define ICONWATCHER_H

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>

// Notices icons added to the icon directories (their top level and hicolor),
// which Qt and libqtxdg otherwise keep reporting as missing.
class IconWatcher : public QObject
{
    Q_OBJECT

public:
    explicit IconWatcher(QObject *parent = nullptr);

signals:
    // Icons that fell back to another one need looking up again.
    void changed();

private:
    void watch();
    void refresh();

    QFileSystemWatcher m_watcher;
    QTimer m_timer;
};

#endif // ICONWATCHER_H
