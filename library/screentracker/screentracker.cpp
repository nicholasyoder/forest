// SPDX-License-Identifier: LGPL-3.0-or-later

#include "screentracker.h"

#include "forestbus.h"
#include "outputtypes.h"

#include <QGuiApplication>
#include <QPoint>
#include <QScreen>
#include <QStringList>

#include <qpa/qplatformscreen.h>

#include <algorithm>
#include <chrono>

using namespace std::chrono_literals;

// Qt substitutes a placeholder screen while the compositor has no outputs, e.g. on another VT.
static bool has_real_screen()
{
    const QList<QScreen *> screens = qApp->screens();
    return std::any_of(screens.begin(), screens.end(),
                       [](QScreen *screen) { return !screen->handle()->isPlaceholder(); });
}

ScreenTracker::ScreenTracker(QObject *parent) : QObject(parent)
{
    debounce_timer.setSingleShot(true);
    connect(&debounce_timer, &QTimer::timeout, this, &ScreenTracker::handle_change);

    for (QScreen *screen : qApp->screens()) {
        tracked_screens << screen;
        watch(screen);
    }

    connect(qApp, &QGuiApplication::screenAdded, this, [this](QScreen *screen) {
        watch(screen);
        schedule_change();
    });
    connect(qApp, &QGuiApplication::screenRemoved, this, &ScreenTracker::schedule_change);

    screens_lost = !has_real_screen();
    last_primary = primary_name();
    forestbus::connectSignal(forestbus::displays, QStringLiteral("primaryChanged"),
                             this, SLOT(handle_primary_setting()));
}

QString ScreenTracker::primary_name() const
{
    QScreen *screen = primary();
    return screen ? screen->name() : QString();
}

// Not debounced: a primary-only change has no screen change behind it.
void ScreenTracker::handle_primary_setting()
{
    if (screens_lost || debounce_timer.isActive())
        return; // handle_change will pick it up
    const QString name = primary_name();
    if (name == last_primary)
        return;
    last_primary = name;
    emit primary_changed();
}

QScreen *ScreenTracker::primary()
{
    const QList<QScreen *> screens = qApp->screens();
    QStringList names;
    QList<QPoint> positions;
    for (QScreen *screen : screens) {
        names << screen->name();
        positions << screen->geometry().topLeft();
    }
    const int index = outputs::pickPrimary(outputs::savedPrimary(), names, positions);
    return index < 0 ? nullptr : screens[index];
}

void ScreenTracker::watch(QScreen *screen)
{
    connect(screen, &QScreen::geometryChanged, this, &ScreenTracker::schedule_change);
}

void ScreenTracker::schedule_change()
{
    if (!has_real_screen()) {
        screens_lost = true;
        debounce_timer.stop();
        return;
    }
    // Nothing is on screen after a VT switch back, so only wait for the outputs to all return.
    debounce_timer.start(screens_lost ? 300ms : 2000ms);
}

void ScreenTracker::handle_change()
{
    screens_lost = false;
    last_primary = primary_name();
    const QList<QScreen *> screens = qApp->screens();
    bool replaced = screens.length() != tracked_screens.length();
    for (const QPointer<QScreen> &screen : std::as_const(tracked_screens)) {
        if (!screen || !screens.contains(screen.data()))
            replaced = true;
    }

    if (replaced) {
        tracked_screens.clear();
        for (QScreen *screen : screens)
            tracked_screens << screen;
        emit screens_replaced();
    } else {
        emit geometry_changed();
    }
}
