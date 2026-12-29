// SPDX-License-Identifier: LGPL-3.0-or-later

#include "panel.h"

#include <QAction>
#include <QIcon>
#include <QMouseEvent>
#include <QStyle>

#include <algorithm>

#include "panelanchor.h"
#include "panelconfig.h"
#include "panelpages.h"
#include "panelseparator.h"
#include "styleproperties.h"
#include "xdgactivation.h"
#include <forest-theme/foresttheme.h>

Panel::Panel(const QString &id, ToplevelTracker *toplevel_tracker, AppIndex *app_index,
             const QString &themes_dir)
    : panel_id(id), themes_dir(themes_dir.isEmpty() ? foresttheme::defaultDir() : themes_dir),
      toplevel_tracker(toplevel_tracker), app_index(app_index)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setWindowFlags(Qt::FramelessWindowHint);

    geometry_manager = new GeometryManager(this);
    context_menu = new QMenu;

    wlayout = new PanelLayout;
    wlayout->setContentsMargins(QMargins(0,0,0,0));
    wlayout->setSpacing(0);

    vlayout = new QVBoxLayout(this);
    vlayout->setContentsMargins(QMargins(0,0,0,0));
    pframe = new panelQFrame();
    pframe->setObjectName("panel");
    pframe->setLayout(wlayout);
    vlayout->addWidget(pframe);
    apply_orientation();
    connect(pframe, &panelQFrame::resized, this, &Panel::update_extent);
}

Panel::~Panel(){
    delete autohide_manager;
    for (const LoadedItem &item : std::as_const(loaded_items))
        destroy_item(item);
    delete context_menu;
    disconnect(pframe, nullptr, this, nullptr);
    delete geometry_manager;
}

QSize Panel::minimumSizeHint() const {
    const int thickness = desired_thickness();
    return is_vertical() ? QSize(thickness, 0) : QSize(0, thickness);
}

// Takes the larger of the theme's baseline (QSS min-width/height, which overrides
// qSmartMinSize) and what the applets need, bounded by any explicit QSS max.
int Panel::desired_thickness() const {
    pframe->ensurePolished();
    const QSize hint = pframe->sizeHint().expandedTo(pframe->minimumSizeHint())
                           .boundedTo(pframe->maximumSize())
                           .expandedTo(pframe->minimumSize());
    return qMax(1, is_vertical() ? hint.width() : hint.height());
}

bool Panel::event(QEvent *event) {
    const bool handled = QWidget::event(event);
    if (event->type() == QEvent::LayoutRequest)
        update_panel_size();
    return handled;
}

void Panel::showsettings(){
    XdgActivation::instance()->launch("forest-settings", {panelpages::panelPath(panel_id)});
}

void Panel::apply_settings(const QSettings &settings, Qt::Edge edge){
    bool autohide = settings.value(panelconfig::autohide, panelconfig::autohide_default).toBool();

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
        autohide_manager->set_delay(settings.value(panelconfig::autohide_delay, panelconfig::autohide_delay_default).toInt());

    fit_contents = settings.value(panelconfig::length, panelconfig::length_default).toString()
        == QLatin1String(panelconfig::length_contents);
    const QString align = settings.value(panelconfig::alignment, panelconfig::alignment_default).toString();
    alignment = align == QLatin1String(panelconfig::alignment_start) ? Align::Start
        : align == QLatin1String(panelconfig::alignment_end) ? Align::End : Align::Center;

    const bool edgeChanged = (edge != geometry_manager->edge());
    const bool orientationChanged = panelOrientation(edge) != panelOrientation(geometry_manager->edge());
    geometry_manager->set_panel_edge(edge);
    if (orientationChanged)
        apply_orientation();
    if (edgeChanged) {
        for (const LoadedItem &item : std::as_const(loaded_items)) {
            if (item.applet)
                item.applet->onPanelEdgeChanged(edge, panelOrientation(edge));
        }
    }
    own_size = panelconfig::readSize(settings, panelconfig::size);
    own_text_size = panelconfig::readSize(settings, panelconfig::text_size);
    apply_scale(/*force_stylesheet=*/false);
    vlayout->setAlignment(pframe, fit_contents ? frame_alignment() : Qt::Alignment());
    update_alignment();
    geometry_manager->set_fixed_size(desired_thickness());
    update_extent();
    geometry_manager->update_geometry();
}

void Panel::unmap() {
    context_menu->close();
    geometry_manager->unmap();
}

void Panel::handle_screen_change() {
    geometry_manager->handle_geometry_change();
}

void Panel::reload_stylesheet() {
    apply_scale(/*force_stylesheet=*/true);
    update_panel_size();
    update_extent();
}

void Panel::apply_scale(bool force_stylesheet) {
    QSettings forestSettings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    forestSettings.sync();
    const panelconfig::PanelScale next =
        panelconfig::resolveScale(own_size, own_text_size, panelconfig::readGlobalScale(forestSettings));
    const bool scaleChanged = next.uiPercent != panel_scale.uiPercent;
    panel_scale = next;

    QString css;
    if (!panel_scale.matchesGlobal) {
        const QString theme = forestSettings.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
        css = foresttheme::stylesheet(themes_dir, foresttheme::chain(themes_dir, theme),
                                      {QStringLiteral("forest"), QStringLiteral("shared")},
                                      panel_scale.uiScale(), panel_scale.textScale());
    }

    if (css.isEmpty()) {
        if (!applied_stylesheet.isEmpty() || !pframe->styleSheet().isEmpty()) {
            applied_stylesheet.clear();
            pframe->setStyleSheet(QString());
        }
    } else if (force_stylesheet || css != applied_stylesheet) {
        applied_stylesheet = css;
        pframe->setStyleSheet(css);
    }

    if (scaleChanged) {
        for (const LoadedItem &item : std::as_const(loaded_items)) {
            if (item.applet)
                item.applet->onPanelScaleChanged(panel_scale.uiScale());
        }
    }
}

void Panel::apply_orientation(){
    const bool vertical = is_vertical();
    wlayout->setDirection(vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    setStyleProperties(pframe, {{"orientation", vertical ? QStringLiteral("vertical") : QStringLiteral("horizontal")}});
}

Qt::Alignment Panel::frame_alignment() const {
    switch (alignment) {
    case Align::Start:  return is_vertical() ? Qt::AlignTop : Qt::AlignLeft;
    case Align::End:    return is_vertical() ? Qt::AlignBottom : Qt::AlignRight;
    case Align::Center: break;
    }
    return is_vertical() ? Qt::AlignVCenter : Qt::AlignHCenter;
}

void Panel::remove_all_except(const QList<PanelItem> &items){
    const qsizetype removed = loaded_items.removeIf([&](const LoadedItem &loaded) {
        const bool keep = std::any_of(items.cbegin(), items.cend(), [&loaded](const PanelItem &item) {
            return item.id == loaded.info.id && item.name == loaded.info.name;
        });
        if (!keep)
            destroy_item(loaded);
        return !keep;
    });
    if (removed > 0) { // its actions may belong to a removed applet
        context_menu->close();
        context_menu->clear();
    }
}

void Panel::set_items(const QList<PanelItem> &items){
    const auto widgets = [this] {
        QList<QWidget *> list;
        for (const LoadedItem &item : std::as_const(loaded_items))
            list.append(item.widget);
        return list;
    };
    const QList<QWidget *> old_widgets = widgets();

    QList<LoadedItem> ordered;
    for (const PanelItem &item : items) {
        const auto loaded = std::find_if(loaded_items.cbegin(), loaded_items.cend(),
                                         [&item](const LoadedItem &l) { return l.info.id == item.id; });
        const LoadedItem entry = loaded != loaded_items.cend() ? *loaded : create_item(item);
        if (entry.widget)
            ordered.append(entry);
    }
    loaded_items = ordered;
    if (wlayout->count() > 0 && widgets() == old_widgets)
        return;

    while (QLayoutItem *child = wlayout->takeAt(0))
        delete child; // not its widget
    wlayout->addStretch();
    int separator_index = 1; // for styling individual separators
    for (const LoadedItem &item : std::as_const(loaded_items)) {
        const bool stretcher = item.info.name == QLatin1String(panelconfig::stretcher_name);
        if (stretcher)
            wlayout->addWidget(item.widget, 1);
        else if (item.info.shrink)
            wlayout->addWidget(item.widget);
        else
            wlayout->addFixedWidget(item.widget);
        if (!item.applet && !stretcher) {
            item.widget->setProperty("SeparatorIndex", separator_index++);
            item.widget->style()->unpolish(item.widget);
            item.widget->style()->polish(item.widget);
        }
    }
    wlayout->addStretch();
    update_alignment();
    update_panel_size();
}

void Panel::update_alignment(){
    if (wlayout->count() == 0)
        return; // no items set yet
    const bool stretched = std::any_of(loaded_items.cbegin(), loaded_items.cend(), [](const LoadedItem &item) {
        return item.info.name == QLatin1String(panelconfig::stretcher_name);
    });
    wlayout->setStretch(0, !stretched && alignment != Align::Start);
    wlayout->setStretch(wlayout->count() - 1, !stretched && alignment != Align::End);
}

void Panel::update_extent(){
    geometry_manager->set_extent(!fit_contents ? 0 : is_vertical() ? pframe->height() : pframe->width(), frame_alignment());
}

Panel::LoadedItem Panel::create_item(const PanelItem &info){
    if (info.name == QLatin1String(panelconfig::stretcher_name))
        return {info, nullptr, new QWidget(pframe)};
    if (!info.factory)
        return {info, nullptr, new PanelSeparator(pframe)};

    PanelAppletContext ctx;
    ctx.instanceId = info.id;
    ctx.panelEdge = edge();
    ctx.orientation = panelOrientation(edge());
    ctx.toplevelTracker = toplevel_tracker;
    ctx.appIndex = app_index;
    ctx.panelScale = panel_scale.uiScale();

    PanelApplet *applet = info.factory->create(ctx, pframe);
    if (!applet) {
        qWarning() << "Panel applet factory returned null:" << info.name << info.id;
        return {};
    }
    QWidget *w = applet->widget();
    if (!w) {
        qWarning() << "Panel applet returned null widget:" << info.name << info.id;
        delete applet;
        return {};
    }
    return {info, applet, w};
}

void Panel::destroy_item(const LoadedItem &item){
    wlayout->removeWidget(item.widget);
    if (item.applet)
        delete item.applet; // owns its widget
    else
        delete item.widget;
}

void Panel::reload_applet(const QString &id){
    for (const LoadedItem &item : std::as_const(loaded_items)) {
        if (item.info.id == id && item.applet)
            item.applet->reloadSettings();
    }
}

const Panel::LoadedItem *Panel::itemForWidget(const QWidget *widget) const {
    if (!widget)
        return nullptr;
    for (const LoadedItem &item : loaded_items) {
        if (item.applet && (widget == item.widget || item.widget->isAncestorOf(widget)))
            return &item;
    }
    return nullptr;
}

void Panel::mouseReleaseEvent(QMouseEvent *event){
    if (event->button() == Qt::RightButton && rect().contains(event->position().toPoint())) {
        showContextMenu(childAt(event->position().toPoint()));
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void Panel::showContextMenu(QWidget *clicked){
    const LoadedItem *entry = itemForWidget(clicked);
    QWidget *anchor = pframe;
    PositionpPolicy policy = CenteredOnMouse;
    if (entry) {
        if (QWidget *customAnchor = entry->applet->contextMenuAnchor(clicked)) {
            anchor = customAnchor;
            policy = EdgeAlignedOnWidget;
        } else if (entry->info.shrink) {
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
        this, &Panel::showsettings);
    XdgActivation::instance()->watch(panelSettings);

    if (entry && entry->info.hasSettings) {
        context_menu->addSeparator();
        const QString settingsPath = panelpages::appletPath(panel_id, entry->info.id);
        QAction *appletSettings = context_menu->addAction(
            QIcon::fromTheme(QStringLiteral("configure")),
            entry->info.displayName + QStringLiteral(" Settings"),
            this, [settingsPath] {
                XdgActivation::instance()->launch(QStringLiteral("forest-settings"), {settingsPath});
            });
        XdgActivation::instance()->watch(appletSettings);
    }

    if (entry)
        entry->applet->populateContextMenu(context_menu, clicked);

    popupMenuOnLauncher(context_menu, anchor, policy);
}

void Panel::update_panel_size() {
    const int thickness = desired_thickness();
    if (thickness == geometry_manager->fixed_size())
        return;
    geometry_manager->set_fixed_size(thickness);
    geometry_manager->update_geometry();
}
