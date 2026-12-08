// SPDX-License-Identifier: LGPL-3.0-or-later

#include "forest.h"
#include "forestbus.h"
#include "layeroverlay.h"
#include "menuanchor.h"
#include "pluginutills.h"
#include "sessionenv.h"
#include "../library/fstyleloader/fstyleloader.h"
#include "../library/fstyleloader/toolkitsync.h"
#include "settings_upgrade_manager.h"

#include <LayerShellQt/Window>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusError>
#include <QElapsedTimer>
#include <QTimer>

#include <algorithm>
#include <memory>
#ifdef __GLIBC__
#include <malloc.h>
#endif

forest::forest(){}

forest::~forest(){}

void forest::setup(){
    // Claimed first so a second instance exits before touching settings or the screen.
    if (!QDBusConnection::sessionBus().registerService(QLatin1String(forestbus::service))){
        qWarning() << forestbus::service << "is already owned (" << QDBusConnection::sessionBus().lastError().message() << "), exiting";
        ::exit(0);
    }

    SettingsUpgradeManager upgrade_manager(this);
    upgrade_manager.perform_upgrades();
    toolkitsync::apply();
    sessionenv::syncProcessCursorEnvFromIndex();

    qApp->setProperty("forestStartupOverlay", true); // read by the notification service
    const QList<QPointer<layeroverlay>> startup_overlays = layeroverlay::showOnAllScreens(Qt::black, layeroverlay::Layer::Overlay, "forest-startup");

    qApp->installEventFilter(new menuanchor::MenuFilter(this));

    // Let forest-startup map first so Biome runs its fade-in while loadplugins() works.
    struct StartupState {
        bool started = false;
        int pending = 0;
        QElapsedTimer elapsed;
    };
    auto state = std::make_shared<StartupState>();
    state->pending = startup_overlays.size();

    auto finishSetup = [this, startup_overlays, state]() {
        if (state->started)
            return;
        state->started = true;
        state->elapsed.start();

        loadstylesheet();
        loadplugins();

        if (!QDBusConnection::sessionBus().registerObject(QLatin1String(forestbus::shell.path), this, QDBusConnection::ExportScriptableSlots))
            qCritical() << "Failed to register" << forestbus::shell.path << "on DBus:" << QDBusConnection::sessionBus().lastError().message();

        // Let desktop/panel paint and ensure forest-startup finished its ~253ms fade-in.
        const qint64 delay = std::max<qint64>(150, 300 - state->elapsed.elapsed());
        QTimer::singleShot(delay, this, [this, startup_overlays]{
            for (layeroverlay *overlay : startup_overlays)
                if (overlay) overlay->close();
            qApp->setProperty("forestStartupOverlay", false);
#ifdef __GLIBC__
            QTimer::singleShot(2000, this, []{ malloc_trim(0); });
#endif
        });
    };

    if (startup_overlays.isEmpty()) {
        finishSetup();
    } else {
        for (layeroverlay *overlay : startup_overlays) {
            if (!overlay) {
                --state->pending;
                continue;
            }
            auto counted = std::make_shared<bool>(false);
            auto onDone = [state, counted, finishSetup]() {
                if (*counted)
                    return;
                *counted = true;
                if (--state->pending <= 0)
                    finishSetup();
            };
            connect(overlay, &layeroverlay::mapped, this, onDone);
            connect(overlay, &QObject::destroyed, this, onDone);
        }
        if (state->pending <= 0)
            finishSetup();
        else
            QTimer::singleShot(100, this, finishSetup);
    }
}

void forest::loadstylesheet(){
    fstyleloader::apply("forest");
}

void forest::reloadCursorEnvironment(){
    sessionenv::syncProcessCursorEnvFromIndex();
}

void forest::loadplugins(){
    QStringList plugin_paths = pluginutills::get_plugin_paths();
    foreach (QString plugin_path, plugin_paths) {
        QPluginLoader plugloader(plugin_path);
        if (plugloader.load()) {
            QObject *plugin = plugloader.instance();
            if (!plugin) continue;

            app_plugin_interface *pluginterface = qobject_cast<app_plugin_interface *>(plugin);
            if (!pluginterface) continue;

            pluginterface->setupPlug();
        }
        else {
            qDebug() << plugloader.errorString();
        }
    }
}
