// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MISCUTILLS_H
#define MISCUTILLS_H

#include <csignal>
#include <functional>
#include <initializer_list>
#include <QColor>
#include <QIcon>
#include <QPointer>
#include <QSize>
#include <QTimer>
#include <QVariant>
#include <QVariantList>

class QScreen;
class QSettings;

namespace miscutills {

    // Call forest dbus method, path should start with 'forest/'
    void call_dbus(QString path, const QVariantList &args = {});
    // Same, without waiting for the reply
    void call_dbus_async(QString path, const QVariantList &args = {});

    // Run bash command, wait for finished, and return output
    QString run_shell_command(QString command);

    // Pad value with zeros
    QString pad_with_zeros(int number);

    // Create a small 30x20 icon of the specified color
    QIcon make_color_icon(QColor color);

    // Parse #AARRGGBB / #RRGGBB / named color, QColor variant, or legacy "r,g,b".
    QColor parse_color(const QVariant &value, const QColor &fallback = QColor());

    // Read a stored color, applying legacy_opacity_key only if the color lacked alpha.
    QColor read_color(const QSettings &settings, const QString &key, const QColor &fallback,
                      const QString &legacy_opacity_key = QString());

    // Store a color as #AARRGGBB and drop any legacy separate opacity key.
    void write_color(QSettings &settings, const QString &key, const QColor &color,
                     const QString &legacy_opacity_key = QString());
};

// Blocks the signals in this thread (call before QApplication so every thread inherits the mask).
sigset_t block_signals(std::initializer_list<int> signums);

// Runs handler on the event loop when a signal in `mask` arrives; delete the result to stop.
QObject *watch_signals(const sigset_t &mask, QObject *parent, std::function<void()> handler);

class RunOnce: public QObject {
    Q_OBJECT
public:
    explicit RunOnce(int delay = 200, QObject *parent = nullptr);
    bool is_pending() const{return timer.isActive();}
signals:
    void activated();
public slots:
    void try_activate();
private:
    QTimer timer;
};

// Debounced screen-layout watcher. Tracks QPointers, not raw QScreen*, since a
// replacement QScreen can reuse a removed one's address.
class ScreenTracker: public QObject {
    Q_OBJECT
public:
    explicit ScreenTracker(QObject *parent = nullptr);

    // Screen for single-screen surfaces (panel, desktop icons, dialogs): the
    // output named by Forest.conf's display/primary_screen if connected, else the top-left one.
    static QScreen* primary();

signals:
    void screens_replaced(); // added/removed/recreated - surfaces on old screens are gone
    void geometry_changed(); // same screens, new geometry
    void primary_changed(); // same screens, display/primary_screen now names another

private slots:
    void handle_primary_setting();

private:
    void watch(QScreen *screen);
    void handle_change();
    QString primary_name() const;

    QList<QPointer<QScreen>> tracked_screens;
    QString last_primary;
    RunOnce runner{2000};
};

#endif // MISCUTILLS_H
