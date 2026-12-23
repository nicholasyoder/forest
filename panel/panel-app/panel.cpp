// SPDX-License-Identifier: LGPL-3.0-or-later

#include "panel.h"

#include <QAction>
#include <QIcon>
#include <QJsonObject>
#include <QMouseEvent>

#include <algorithm>

#include "appindex.h"
#include "forestbus.h"
#include "iconwatcher.h"
#include "panelanchor.h"
#include "panelconfig.h"
#include "panelpages.h"
#include "panelseparator.h"
#include "pluginloader.h"
#include "topleveltracker.h"
#include "xdgactivation.h"

panel::panel(){}

panel::~panel(){
    clear_applets();
    delete context_menu;
}

void panel::setupPlug(){
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowFlags(Qt::FramelessWindowHint);

    geometry_manager = new GeometryManager(this);
    toplevel_tracker = new ToplevelTracker(this);
    app_index = new AppIndex(this);
    connect(new IconWatcher(this), &IconWatcher::changed, app_index, &AppIndex::changed);
    context_menu = new QMenu;
    XdgActivation::instance();

    wlayout = new QHBoxLayout;
    wlayout->setContentsMargins(QMargins(0,0,0,0));
    wlayout->setSpacing(0);

    QVBoxLayout *vlayout = new QVBoxLayout(this);
    vlayout->setContentsMargins(QMargins(0,0,0,0));
    pframe = new panelQFrame();
    pframe->setObjectName("panel");
    pframe->setLayout(wlayout);
    vlayout->addWidget(pframe);
    connect(pframe, &panelQFrame::resized, this, &panel::update_panel_size);

    loadsettings();
    loadplugins();

    if (!QDBusConnection::sessionBus().registerObject(QLatin1String(forestbus::panel.path), this, QDBusConnection::ExportScriptableSlots))
        qCritical() << "Failed to register" << forestbus::panel.path << "on DBus:" << QDBusConnection::sessionBus().lastError().message();

    show();
}

void panel::showsettings(){
    XdgActivation::instance()->launch("forest-settings", {panelpages::panelPath(panel_id)});
}

void panel::reloadsettings(){
    settings->sync();
    loadsettings();
}

void panel::loadsettings(){
    panel_id = panelconfig::readPanels(*settings).constFirst().id;
    settings->beginGroup(panel_id);
    bool autohide = settings->value(panelconfig::autohide, panelconfig::autohide_default).toBool();

    // only reserve screen space for panel if it is always visible
    geometry_manager->set_reserve_screen_space(!autohide);

    if (autohide && !autohide_manager){
        autohide_manager = new AutoHideManager(geometry_manager, this);
        autohide_manager->start();
    }
    else if (!autohide && autohide_manager){
        delete autohide_manager; // expands the panel
        autohide_manager = nullptr;
    }
    if (autohide_manager)
        autohide_manager->set_delay(settings->value(panelconfig::autohide_delay, panelconfig::autohide_delay_default).toInt());

    const QString position = settings->value(panelconfig::position, panelconfig::position_default).toString();
    settings->endGroup();
    const Qt::Edge edge = panelconfig::edgeFromPosition(position);
    const bool edgeChanged = (edge != geometry_manager->edge());
    geometry_manager->set_panel_edge(edge);
    geometry_manager->update_geometry();

    if (edgeChanged) {
        const Qt::Orientation orientation = panelOrientation(edge);
        for (const LoadedApplet &entry : std::as_const(loaded_applets)) {
            if (entry.applet)
                entry.applet->onPanelEdgeChanged(edge, orientation);
        }
    }
}

void panel::loadplugins(){
    int sindex = 1; // for styling individual separators
    const panelconfig::PanelEntry config = panelconfig::readPanels(*settings).constFirst();
    for (const panelconfig::PluginEntry &entry : config.applets){
        if (entry.name == QLatin1String(panelconfig::separator_name)){
            auto *sepframe = new PanelSeparator;
            sepframe->setProperty("SeparatorIndex", sindex);
            wlayout->addWidget(sepframe);
            sindex++;
        }
        else {
            addplugin(entry.name, entry.id);
        }
    }

    if (numofstretchplugs == 0)
        wlayout->addStretch(1);
}

void panel::clear_applets(){
    for (const LoadedApplet &entry : std::as_const(loaded_applets)) {
        if (entry.widget && wlayout)
            wlayout->removeWidget(entry.widget);
        delete entry.applet;
    }
    loaded_applets.clear();
    numofstretchplugs = 0;

    if (!wlayout)
        return;
    QLayoutItem *child;
    while ((child = wlayout->takeAt(0)) != nullptr) {
        delete child->widget();
        delete child;
    }
}

void panel::reloadplugins(){
    settings->sync();
    clear_applets();
    loadplugins();
}

void panel::addplugin(const QString &name, const QString &instanceId){
    const QString path = panelconfig::appletLibraryPath(name);
    if (path.isEmpty()) {
        qWarning() << "Invalid panel applet name:" << name;
        return;
    }

    QString err;
    QJsonObject info;
    PanelAppletFactory *factory = pluginloader::load<PanelAppletFactory>(
        path, QLatin1String(FOREST_PANEL_APPLET_FACTORY_IID), &err, &info);
    if (!factory) {
        qWarning() << "Panel plugin failed to load:" << name << "(" << path << ")" << err;
        return;
    }

    const bool loaded = std::any_of(loaded_applets.cbegin(), loaded_applets.cend(),
                                    [&name](const LoadedApplet &entry) { return entry.name == name; });
    if (loaded && !info.value(QStringLiteral("multiple")).toBool()) {
        qWarning() << "Skipping" << instanceId << "- only one" << name << "applet is supported";
        return;
    }

    const Qt::Edge edge = geometry_manager ? geometry_manager->edge() : Qt::BottomEdge;
    PanelAppletContext ctx;
    ctx.instanceId = instanceId;
    ctx.panelEdge = edge;
    ctx.orientation = panelOrientation(edge);
    ctx.toplevelTracker = toplevel_tracker;
    ctx.appIndex = app_index;

    PanelApplet *applet = factory->create(ctx, pframe);
    if (!applet) {
        qWarning() << "Panel applet factory returned null:" << name << instanceId;
        return;
    }
    QWidget *w = applet->widget();
    if (!w) {
        qWarning() << "Panel applet returned null widget:" << name << instanceId;
        delete applet;
        return;
    }

    const bool stretch = info.value(QStringLiteral("stretch")).toBool();
    if (stretch)
        numofstretchplugs++;

    wlayout->addWidget(w, stretch ? 5 : 0);

    LoadedApplet entry;
    entry.name = name;
    entry.id = instanceId;
    entry.displayName = info.value(QStringLiteral("name")).toString();
    entry.hasSettings = info.value(QStringLiteral("settings")).toBool();
    entry.stretch = stretch;
    entry.applet = applet;
    entry.widget = w;
    loaded_applets.append(std::move(entry));
}

void panel::reloadapplet(const QString &id){
    for (const LoadedApplet &entry : std::as_const(loaded_applets)) {
        if (entry.id == id && entry.applet)
            entry.applet->reloadSettings();
    }
}

const panel::LoadedApplet *panel::appletForWidget(const QWidget *widget) const {
    if (!widget)
        return nullptr;
    for (const LoadedApplet &entry : loaded_applets) {
        if (entry.widget && (widget == entry.widget || entry.widget->isAncestorOf(widget)))
            return &entry;
    }
    return nullptr;
}

void panel::mouseReleaseEvent(QMouseEvent *event){
    if (event->button() == Qt::RightButton && rect().contains(event->position().toPoint())) {
        showContextMenu(childAt(event->position().toPoint()));
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void panel::showContextMenu(QWidget *clicked){
    if (!context_menu || !pframe)
        return;

    const LoadedApplet *entry = appletForWidget(clicked);
    QWidget *anchor = pframe;
    PositionpPolicy policy = CenteredOnMouse;
    if (entry && entry->applet && entry->widget) {
        if (QWidget *customAnchor = entry->applet->contextMenuAnchor(clicked)) {
            anchor = customAnchor;
            policy = EdgeAlignedOnWidget;
        } else if (entry->stretch) {
            anchor = entry->widget;
            policy = CenteredOnMouse;
        } else {
            anchor = entry->widget;
            policy = CenteredOnWidget;
        }
    }

    if (menuClosedByLauncherClick(context_menu, anchor))
        return;

    context_menu->clear();

    QAction *panelSettings = context_menu->addAction(
        QIcon::fromTheme(QStringLiteral("preferences-system")), tr("Panel Settings"),
        this, &panel::showsettings);
    XdgActivation::instance()->watch(panelSettings);

    if (entry && entry->hasSettings) {
        context_menu->addSeparator();
        const QString settingsPath = panelpages::appletPath(panel_id, entry->id);
        QAction *appletSettings = context_menu->addAction(
            QIcon::fromTheme(QStringLiteral("configure")),
            entry->displayName + QStringLiteral(" Settings"),
            this, [settingsPath] {
                XdgActivation::instance()->launch(QStringLiteral("forest-settings"), {settingsPath});
            });
        XdgActivation::instance()->watch(appletSettings);
    }

    if (entry && entry->applet)
        entry->applet->populateContextMenu(context_menu, clicked);

    popupMenuOnLauncher(context_menu, anchor, policy);
}

void panel::update_panel_size() {
    // Hacky way to make the panel size change when the theme changes
    if (geometry_manager && pframe) {
        geometry_manager->set_fixed_size(pframe->height());
        geometry_manager->update_geometry();
    }
}
