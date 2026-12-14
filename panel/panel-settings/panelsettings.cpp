// SPDX-License-Identifier: LGPL-3.0-or-later

#include "panelsettings.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QHelpEvent>
#include <QJsonObject>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStyleOptionToolButton>
#include <QToolTip>

#include <algorithm>

#include "forestbus.h"
#include "panelconfig.h"
#include "panelpluginterface.h"
#include "pluginloader.h"
#include "settingsbinder.h"
#include "settingsrow.h"

namespace {
constexpr int kButtonGap = 2;
}

PanelSettings::PanelSettings() = default;

AppletDelegate::AppletDelegate(QAbstractItemView *view)
    : QStyledItemDelegate(view), view(view)
{
    gear_icon = QIcon::fromTheme(QStringLiteral("configure"));
    remove_icon = QIcon::fromTheme(QStringLiteral("edit-delete"),
                                   QIcon::fromTheme(QStringLiteral("list-remove")));

    style_source = new QToolButton(view->viewport());
    style_source->setObjectName(QStringLiteral("appletSettingsButton"));
    style_source->setIcon(gear_icon);
    style_source->hide();

    view->viewport()->setMouseTracking(true);
    view->viewport()->installEventFilter(this);
}

bool AppletDelegate::show_gear(const QModelIndex &index)
{
    return !index.data(SettingsPathRole).toString().isEmpty();
}

QSize AppletDelegate::button_size() const
{
    style_source->ensurePolished();
    return style_source->sizeHint();
}

QRect AppletDelegate::remove_rect(const QRect &row) const
{
    const QSize size = button_size();
    return QRect(QPoint(row.right() - size.width() + 1, row.center().y() - size.height() / 2), size);
}

QRect AppletDelegate::gear_rect(const QRect &row) const
{
    const QSize size = button_size();
    const QRect rem = remove_rect(row);
    return QRect(QPoint(rem.left() - kButtonGap - size.width(), row.center().y() - size.height() / 2), size);
}

AppletDelegate::Action AppletDelegate::hit_test(const QModelIndex &index, const QRect &row, const QPoint &pos) const
{
    if (remove_rect(row).contains(pos))
        return Action::Remove;
    if (show_gear(index) && gear_rect(row).contains(pos))
        return Action::Settings;
    return Action::None;
}

QSize AppletDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    size.setHeight(qMax(size.height(), button_size().height()));
    return size;
}

// Delegates get no hover position, so track which row's button the pointer is over.
bool AppletDelegate::eventFilter(QObject *object, QEvent *event)
{
    if (object == view->viewport()) {
        const QEvent::Type type = event->type();
        if (type == QEvent::MouseMove || type == QEvent::MouseButtonPress
            || type == QEvent::MouseButtonRelease || type == QEvent::Leave) {
            QPersistentModelIndex over_row;
            Action over_action = Action::None;
            if (type != QEvent::Leave) {
                const QPoint pos = static_cast<QMouseEvent*>(event)->position().toPoint();
                const QModelIndex index = view->indexAt(pos);
                if (index.isValid()) {
                    const Action hit = hit_test(index, view->visualRect(index), pos);
                    if (hit != Action::None) {
                        over_row = index;
                        over_action = hit;
                    }
                }
            }
            QPersistentModelIndex now_pressed_row = pressed_row;
            Action now_pressed_action = pressed_action;
            if (type == QEvent::MouseButtonPress) {
                now_pressed_row = over_row;
                now_pressed_action = over_action;
            } else if (type == QEvent::MouseButtonRelease || type == QEvent::Leave) {
                now_pressed_row = QPersistentModelIndex();
                now_pressed_action = Action::None;
            }
            if (over_row != hovered_row || over_action != hovered_action
                || now_pressed_row != pressed_row || now_pressed_action != pressed_action) {
                hovered_row = std::move(over_row);
                hovered_action = over_action;
                pressed_row = std::move(now_pressed_row);
                pressed_action = now_pressed_action;
                view->viewport()->update();
            }
        }
    }
    return QStyledItemDelegate::eventFilter(object, event);
}

void AppletDelegate::draw_button(QPainter *painter, const QRect &rect, const QIcon &icon,
                                 bool is_hovered, bool is_pressed) const
{
    QStyleOptionToolButton opt;
    opt.initFrom(style_source);
    opt.rect = rect;
    opt.state = QStyle::State_Enabled | QStyle::State_Raised;
    if (is_hovered)
        opt.state |= QStyle::State_MouseOver;
    if (is_pressed)
        opt.state |= QStyle::State_Sunken;
    opt.icon = icon;
    opt.iconSize = style_source->iconSize();
    opt.toolButtonStyle = Qt::ToolButtonIconOnly;
    opt.features = QStyleOptionToolButton::None;
    style_source->style()->drawComplexControl(QStyle::CC_ToolButton, &opt, painter, style_source);
}

void AppletDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    QStyledItemDelegate::paint(painter, option, index);

    draw_button(painter, remove_rect(option.rect), remove_icon,
                hovered_row == index && hovered_action == Action::Remove,
                pressed_row == index && pressed_action == Action::Remove);

    if (show_gear(index)) {
        draw_button(painter, gear_rect(option.rect), gear_icon,
                    hovered_row == index && hovered_action == Action::Settings,
                    pressed_row == index && pressed_action == Action::Settings);
    }
}

bool AppletDelegate::editorEvent(QEvent *event, QAbstractItemModel *model,
                                 const QStyleOptionViewItem &option, const QModelIndex &index)
{
    if (event->type() == QEvent::MouseButtonPress) {
        auto *me = static_cast<QMouseEvent*>(event);
        if (me->button() == Qt::LeftButton) {
            const Action hit = hit_test(index, option.rect, me->position().toPoint());
            if (hit != Action::None) {
                click_row = index;
                click_action = hit;
                return true;
            }
        }
    } else if (event->type() == QEvent::MouseButtonRelease) {
        auto *me = static_cast<QMouseEvent*>(event);
        if (me->button() == Qt::LeftButton) {
            const Action hit = hit_test(index, option.rect, me->position().toPoint());
            const bool matched = (click_row == index && click_action == hit && hit != Action::None);
            click_row = QPersistentModelIndex();
            click_action = Action::None;
            if (matched) {
                if (hit == Action::Settings)
                    emit gearClicked(index.data(SettingsPathRole).toString());
                else if (hit == Action::Remove)
                    emit removeClicked(index.row());
                return true;
            }
            if (hit != Action::None)
                return true;
        }
    }
    return QStyledItemDelegate::editorEvent(event, model, option, index);
}

bool AppletDelegate::helpEvent(QHelpEvent *event, QAbstractItemView *view,
                               const QStyleOptionViewItem &option, const QModelIndex &index)
{
    if (event->type() == QEvent::ToolTip) {
        const Action hit = hit_test(index, option.rect, event->pos());
        const QString name = index.data(Qt::DisplayRole).toString();
        if (hit == Action::Settings) {
            QToolTip::showText(event->globalPos(), tr("%1 Settings").arg(name), view);
            return true;
        }
        if (hit == Action::Remove) {
            QToolTip::showText(event->globalPos(), tr("Remove %1").arg(name), view);
            return true;
        }
    }
    return QStyledItemDelegate::helpEvent(event, view, option, index);
}

QList<settings_page*> PanelSettings::pages()
{
    panel_page = new settings_page(QStringLiteral("desktop/panel"), QStringLiteral("Panel"),
                                   QStringLiteral("preferences-desktop"), 20);
    panel_page->set_keywords({
        QStringLiteral("taskbar"), QStringLiteral("applets"), QStringLiteral("plugins"),
        QStringLiteral("widgets"), QStringLiteral("position"), QStringLiteral("autohide"),
        QStringLiteral("top"), QStringLiteral("bottom"),
    });

    auto *binder = new SettingsBinder(QStringLiteral("Forest"), QStringLiteral("Panel"), QString(), this);
    binder->set_callback([] { forestbus::callAsync(forestbus::panel, QStringLiteral("reloadsettings")); });
    connect(panel_page, &settings_category::opened, binder, &SettingsBinder::load);
    connect(panel_page, &settings_category::opened, this, &PanelSettings::load_applets);

    auto *behavior_group = new settings_widget_group(QStringLiteral("Behavior"));
    panel_page->add_child(behavior_group);

    auto *position_select = new QComboBox();
    position_select->addItems({QStringLiteral("Top"), QStringLiteral("Bottom")});
    binder->bind(position_select, panelconfig::position, panelconfig::position_default);
    behavior_group->add_child(new settings_widget(QStringLiteral("Position"), QString(), position_select));

    auto *autohide_check = new QCheckBox();
    binder->bind(autohide_check, panelconfig::autohide, panelconfig::autohide_default);
    behavior_group->add_child(new settings_widget(QStringLiteral("Hide when not in use"), QString(), autohide_check));

    auto *autohide_delay_input = new QSpinBox();
    autohide_delay_input->setRange(0, 10000);
    autohide_delay_input->setSingleStep(100);
    autohide_delay_input->setSuffix(QStringLiteral(" ms"));
    binder->bind(autohide_delay_input, panelconfig::autohide_delay, panelconfig::autohide_delay_default);
    behavior_group->add_child(new settings_widget(QStringLiteral("Hide delay"), QString(), autohide_delay_input));
    connect(autohide_check, &QCheckBox::toggled, autohide_delay_input, &QWidget::setVisible);
    autohide_delay_input->setVisible(autohide_check->isChecked());

    auto *applets_group = new settings_widget_group(QStringLiteral("Applets"));
    panel_page->add_child(applets_group);

    applet_list_w = new ListWidget;
    applet_list_w->setObjectName(QStringLiteral("appletList"));
    applet_list_w->setDragDropMode(QAbstractItemView::InternalMove);
    auto *delegate = new AppletDelegate(applet_list_w);
    connect(delegate, &AppletDelegate::gearClicked, panel_page,
            [this](const QString &path) { emit panel_page->open_requested(path); });
    connect(delegate, &AppletDelegate::removeClicked, this, &PanelSettings::remove_applet);
    applet_list_w->setItemDelegate(delegate);

    reorder_listener = new ReorderListener(applet_list_w);
    connect(reorder_listener, &ReorderListener::reordered, this, &PanelSettings::set_applets);
    applet_list_w->installEventFilter(reorder_listener);
    applets_group->add_child(new settings_widget(QString(), QString(), applet_list_w));

    add_button = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), tr("Add..."));
    add_menu = new QMenu(add_button);
    connect(add_menu, &QMenu::aboutToShow, this, &PanelSettings::populate_add_menu);
    add_button->setMenu(add_menu);
    applets_group->add_child(new settings_widget(tr("Add applet"), QString(), add_button));

    load_applets();
    return {panel_page};
}

void PanelSettings::scan_catalog()
{
    catalog.clear();
    QDir panelDir(panelconfig::defaultAppletDir());
    for (const QString &file : panelDir.entryList({QStringLiteral("lib*.so")}, QDir::Files, QDir::Name)) {
        const QString appletName = panelconfig::appletNameFromLibraryFile(file);
        if (appletName.isEmpty())
            continue;
        // Metadata only: verifying IID and reading JSON without dlopen().
        const auto info = pluginloader::readMetadata(
            panelDir.filePath(file), QLatin1String(FOREST_PANEL_APPLET_FACTORY_IID));
        if (!info)
            continue;
        const QString displayName = info->value(QStringLiteral("name")).toString();
        if (displayName.isEmpty())
            continue;
        catalog.insert(appletName, {
            appletName,
            displayName,
            info->value(QStringLiteral("settings")).toString(),
        });
    }
}

void PanelSettings::populate_add_menu()
{
    if (!add_menu)
        return;
    scan_catalog();
    add_menu->clear();

    QList<AppletMeta> sorted = catalog.values();
    std::sort(sorted.begin(), sorted.end(), [](const AppletMeta &a, const AppletMeta &b) {
        return a.displayName.localeAwareCompare(b.displayName) < 0;
    });

    for (const AppletMeta &meta : sorted) {
        const QString appletName = meta.name;
        add_menu->addAction(meta.displayName, this, [this, appletName] { add_applet(appletName); });
    }
    if (!sorted.isEmpty())
        add_menu->addSeparator();
    add_menu->addAction(tr("Separator"), this, [this] {
        add_applet(QLatin1String(panelconfig::separator_name));
    });
}

void PanelSettings::append_row(const QString &name, const QString &id)
{
    QString displayName;
    QString settingsPath;
    if (name == QLatin1String(panelconfig::separator_name)) {
        displayName = tr("Separator");
    } else if (catalog.contains(name)) {
        const AppletMeta &meta = catalog.value(name);
        displayName = meta.displayName;
        settingsPath = meta.settingsPath;
    } else {
        // Keep unresolvable rows so saving doesn't silently drop them.
        qWarning() << "Panel applet unavailable:" << name;
        displayName = tr("%1 (unavailable)").arg(name);
    }

    auto *item = new QListWidgetItem(displayName);
    item->setData(AppletDelegate::SettingsPathRole, settingsPath);
    item->setData(AppletDelegate::AppletNameRole, name);
    item->setData(AppletDelegate::InstanceIdRole, id);
    applet_list_w->addItem(item);
}

void PanelSettings::load_applets()
{
    QSignalBlocker listBlocker(applet_list_w);
    QSignalBlocker reorderBlocker(reorder_listener);
    applet_list_w->clear();
    scan_catalog();

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    for (const panelconfig::PluginEntry &entry : panelconfig::readPlugins(settings))
        append_row(entry.name, entry.id);

    sync_applet_visibility();
}

void PanelSettings::add_applet(const QString &name)
{
    QSet<QString> usedIds;
    for (int i = 0; i < applet_list_w->count(); ++i)
        usedIds.insert(applet_list_w->item(i)->data(AppletDelegate::InstanceIdRole).toString());

    const QString id = panelconfig::makeInstanceId(name, usedIds);
    {
        QSignalBlocker reorderBlocker(reorder_listener);
        append_row(name, id);
    }
    set_applets();
}

void PanelSettings::remove_applet(int row)
{
    if (row < 0 || row >= applet_list_w->count())
        return;
    {
        QSignalBlocker reorderBlocker(reorder_listener);
        delete applet_list_w->takeItem(row);
    }
    set_applets();
}

void PanelSettings::sync_applet_visibility()
{
    if (!panel_page || !applet_list_w)
        return;

    QSet<QString> activeSettingsPaths;
    for (int i = 0; i < applet_list_w->count(); ++i) {
        const QString settingsPath = applet_list_w->item(i)->data(AppletDelegate::SettingsPathRole).toString();
        if (!settingsPath.isEmpty())
            activeSettingsPaths.insert(settingsPath);
    }
    for (auto it = catalog.cbegin(); it != catalog.cend(); ++it) {
        if (!it->settingsPath.isEmpty())
            panel_page->set_child_visible(it->settingsPath, activeSettingsPaths.contains(it->settingsPath));
    }
}

void PanelSettings::set_applets()
{
    QList<panelconfig::PluginEntry> entries;
    entries.reserve(applet_list_w->count());
    for (int i = 0; i < applet_list_w->count(); ++i) {
        const QListWidgetItem *item = applet_list_w->item(i);
        entries.append({
            item->data(AppletDelegate::AppletNameRole).toString(),
            item->data(AppletDelegate::InstanceIdRole).toString(),
        });
    }

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    panelconfig::writePlugins(settings, entries);
    settings.sync();
    sync_applet_visibility();

    const bool ok = settings.status() == QSettings::NoError;
    settingsrow::flash(settingsrow::row_of(applet_list_w), "saved", ok ? "true" : "error", ok ? 1000 : 3000);

    forestbus::callAsync(forestbus::panel, QStringLiteral("reloadplugins"));
}
