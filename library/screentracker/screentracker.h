// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FOREST_SCREENTRACKER_H
#define FOREST_SCREENTRACKER_H

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

class QScreen;

// Debounced screen-layout watcher. Tracks QPointers, not raw QScreen*, since a
// replacement QScreen can reuse a removed one's address.
class ScreenTracker : public QObject {
    Q_OBJECT
public:
    explicit ScreenTracker(QObject *parent = nullptr);

    // Screen for single-screen surfaces (panel, desktop icons, dialogs): the
    // output named by Forest.conf's display/primary_screen if connected, else the top-left one.
    static QScreen *primary();

signals:
    void screens_replaced(); // added/removed/recreated - surfaces on old screens are gone
    void geometry_changed(); // same screens, new geometry
    void primary_changed();  // same screens, display/primary_screen now names another

private slots:
    void handle_primary_setting();

private:
    void watch(QScreen *screen);
    void schedule_change();
    void handle_change();
    QString primary_name() const;

    QList<QPointer<QScreen>> tracked_screens;
    QString last_primary;
    QTimer debounce_timer;
    bool screens_lost = false; // no real screen since the last handled change
};

#endif // FOREST_SCREENTRACKER_H
