// SPDX-License-Identifier: LGPL-3.0-or-later

#include "panelhost.h"

#include <QApplication>
#include <QDynamicPropertyChangeEvent>
#include <QEvent>
#include <QJsonObject>
#include <QtDBus>

#include <algorithm>

#include "appindex.h"
#include "forestbus.h"
#include "iconwatcher.h"
#include "paneltooltip.h"
#include "pluginloader.h"
#include "screentracker.h"
#include "topleveltracker.h"
#include "xdgactivation.h"

PanelHost::PanelHost(){}

PanelHost::~PanelHost(){
    qDeleteAll(shown_panels); // before the tracker and index their applets use
}

void PanelHost::setupPlug(){
    toplevel_tracker = new ToplevelTracker(this);
    app_index = new AppIndex(this);
    connect(new IconWatcher(this), &IconWatcher::changed, app_index, &AppIndex::changed);
    XdgActivation::instance();
    new PanelTooltip(this);
    auto *screens = new ScreenTracker(this);
    connect(screens, &ScreenTracker::screens_replaced, this, &PanelHost::handle_screen_change);
    connect(screens, &ScreenTracker::geometry_changed, this, &PanelHost::handle_screen_change);
    connect(screens, &ScreenTracker::primary_changed, this, &PanelHost::handle_screen_change);
    qApp->installEventFilter(this);

    reload();

    if (!QDBusConnection::sessionBus().registerObject(QLatin1String(forestbus::panel.path), this, QDBusConnection::ExportScriptableSlots))
        qCritical() << "Failed to register" << forestbus::panel.path << "on DBus:" << QDBusConnection::sessionBus().lastError().message();
}

void PanelHost::reload(){
    settings->sync();

    struct Wanted {
        panelconfig::PanelEntry config;
        QList<PanelItem> items;
    };
    QList<Wanted> wanted;
    QSet<QString> used_singles;
    for (const panelconfig::PanelEntry &config : panelconfig::readPanels(*settings)) {
        if (!config.edge) {
            qWarning() << "Not showing" << config.id << "- there is no free screen edge for it";
            continue;
        }
        const QString position = settings->value(config.id + '/' + panelconfig::position, panelconfig::position_default).toString();
        if (panelconfig::edgeFromPosition(position) != *config.edge)
            qWarning() << "Showing" << config.id << "at" << *config.edge << "- another panel is already at" << position;
        wanted.append({config, resolve_items(config.applets, used_singles)});
    }

    // Everything unwanted goes first: an applet moving to another panel may own a D-Bus name.
    const QList<Panel *> old_panels = std::exchange(shown_panels, {});
    QList<Panel *> old_kept;
    QHash<QString, Panel *> kept;
    for (Panel *panel : old_panels) {
        const auto match = std::find_if(wanted.cbegin(), wanted.cend(),
                                        [panel](const Wanted &w) { return w.config.id == panel->id(); });
        if (match == wanted.cend()) {
            delete panel;
            continue;
        }
        panel->remove_all_except(match->items);
        old_kept.append(panel);
        kept.insert(panel->id(), panel);
    }

    // Keep the longest prefix of wanted already mapped in oldest-first order; unmap
    // the rest first so their recreated layer surfaces land after it in `panels` order.
    QSet<QString> stay_mapped;
    qsizetype old_idx = 0;
    for (const Wanted &entry : std::as_const(wanted)) {
        const Panel *panel = kept.value(entry.config.id);
        if (!panel)
            break;
        while (old_idx < old_kept.size() && old_kept.at(old_idx) != panel)
            ++old_idx;
        if (old_idx >= old_kept.size())
            break;
        stay_mapped.insert(entry.config.id);
        ++old_idx;
    }
    for (Panel *panel : std::as_const(old_kept)) {
        if (!stay_mapped.contains(panel->id()))
            panel->unmap();
    }

    for (const Wanted &entry : std::as_const(wanted)) {
        Panel *panel = kept.value(entry.config.id);
        if (!panel)
            panel = new Panel(entry.config.id, toplevel_tracker, app_index, themes_dir);
        settings->beginGroup(entry.config.id);
        panel->apply_settings(*settings, *entry.config.edge);
        settings->endGroup();
        panel->set_items(entry.items);
        shown_panels.append(panel);
    }
}

QList<PanelItem> PanelHost::resolve_items(const QList<panelconfig::PluginEntry> &entries, QSet<QString> &used_singles) const {
    QList<PanelItem> items;
    for (const panelconfig::PluginEntry &entry : entries) {
        PanelItem item;
        item.name = entry.name;
        item.id = entry.id;
        if (panelconfig::isBuiltIn(entry.name)) {
            items.append(item);
            continue;
        }

        const QString path = panelconfig::appletLibraryPath(entry.name);
        if (path.isEmpty()) {
            qWarning() << "Invalid panel applet name:" << entry.name;
            continue;
        }
        QString err;
        QJsonObject info;
        item.factory = pluginloader::load<PanelAppletFactory>(
            path, QLatin1String(FOREST_PANEL_APPLET_FACTORY_IID), &err, &info);
        if (!item.factory) {
            qWarning() << "Panel plugin failed to load:" << entry.name << "(" << path << ")" << err;
            continue;
        }
        if (!info.value(QStringLiteral("multiple")).toBool()) {
            if (used_singles.contains(entry.name)) {
                qWarning() << "Skipping" << entry.id << "- only one" << entry.name << "applet is supported";
                continue;
            }
            used_singles.insert(entry.name);
        }
        item.displayName = info.value(QStringLiteral("name")).toString();
        item.hasSettings = info.value(QStringLiteral("settings")).toBool();
        item.shrink = info.value(QStringLiteral("shrink")).toBool();
        items.append(item);
    }
    return items;
}

void PanelHost::reloadapplet(const QString &id){
    for (Panel *panel : std::as_const(shown_panels))
        panel->reload_applet(id);
}

void PanelHost::handle_screen_change(){
    for (Panel *panel : std::as_const(shown_panels))
        panel->handle_screen_change();
}

void PanelHost::reload_stylesheets(){
    for (Panel *panel : std::as_const(shown_panels))
        panel->reload_stylesheet();
}

bool PanelHost::eventFilter(QObject *watched, QEvent *event){
    if (watched == qApp) {
        if (event->type() == QEvent::DynamicPropertyChange) {
            if (static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "_forest_style_revision")
                reload_stylesheets();
        } else if (event->type() == QEvent::ApplicationFontChange) {
            reload_stylesheets();
        }
    }
    return QObject::eventFilter(watched, event);
}
