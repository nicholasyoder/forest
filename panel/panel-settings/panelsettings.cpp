// SPDX-License-Identifier: LGPL-3.0-or-later

#include "panelsettings.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QHideEvent>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QStyleOptionToolButton>
#include <QTimer>
#include <QToolTip>

#include <algorithm>

#include "forestbus.h"
#include "panelanchor.h"
#include "panelconfig.h"
#include "panelpages.h"
#include "panelpluginterface.h"
#include "pluginloader.h"
#include "settingsbinder.h"
#include "settingsrow.h"

namespace {
constexpr int kButtonGap = 2;
constexpr int kLiveThrottleMs = 35;

// Runs accepted once the user agrees, unless context is gone by then.
void ask(QWidget *parent, const QString &title, const QString &text, QObject *context, std::function<void()> accepted)
{
    auto *box = new QMessageBox(QMessageBox::Question, title, text, QMessageBox::Cancel, parent->window());
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setDefaultButton(box->addButton(QObject::tr("Remove"), QMessageBox::AcceptRole));
    QObject::connect(box, &QDialog::accepted, context, std::move(accepted));
    box->open();
}

// Applies changes made to Panel.conf, and flashes control's row. Deletes the settings of
// removed_ids once the panel has let go of them.
bool apply(settings_page *page, QSettings &settings, QWidget *control, const QStringList &removed_ids = {})
{
    settings.sync();
    const bool ok = settings.status() == QSettings::NoError;
    settingsrow::flash(settingsrow::row_of(control), "saved", ok ? "true" : "error", ok ? 1000 : 3000);
    if (!ok)
        return false;

    // Drops the removed applets' pages along with their pending edits.
    emit page->panels_changed();

    const QDBusPendingCall call = forestbus::callAsync(forestbus::panel, QStringLiteral("reload"));
    if (removed_ids.isEmpty())
        return true;
    const auto delete_settings = [removed_ids] {
        for (const QString &id : removed_ids)
            QFile::remove(panelconfig::instanceFile(id));
    };
    // Not before the panel answers, or the live applet could write the file back.
    if (call.isFinished()) { // no session bus; a watcher would never fire
        delete_settings();
        return true;
    }
    auto *watcher = new QDBusPendingCallWatcher(call, qApp);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher, [watcher, delete_settings] {
        delete_settings();
        watcher->deleteLater();
    });
    return true;
}

} // namespace

AppletDelegate::AppletDelegate(QAbstractItemView *view)
    : QStyledItemDelegate(view), view(view)
{
    gear_icon = QIcon::fromTheme(QStringLiteral("configure"));
    move_icon = QIcon::fromTheme(QStringLiteral("go-jump"), QIcon::fromTheme(QStringLiteral("go-next")));
    remove_icon = QIcon::fromTheme(QStringLiteral("edit-delete"),
                                   QIcon::fromTheme(QStringLiteral("list-remove")));

    style_source = new QToolButton(view->viewport());
    style_source->setObjectName(QStringLiteral("appletSettingsButton"));
    style_source->setIcon(gear_icon);
    style_source->hide();

    view->viewport()->setMouseTracking(true);
    view->viewport()->installEventFilter(this);
}

void AppletDelegate::set_can_move(bool can)
{
    can_move = can;
    view->viewport()->update();
}

void AppletDelegate::set_can_remove(bool can)
{
    can_remove = can;
    view->viewport()->update();
}

QList<AppletDelegate::Action> AppletDelegate::actions(const QModelIndex &index) const
{
    QList<Action> list;
    if (can_remove)
        list.append(Action::Remove);
    if (can_move)
        list.append(Action::Move);
    if (index.data(HasSettingsRole).toBool())
        list.append(Action::Settings);
    return list;
}

QSize AppletDelegate::button_size() const
{
    style_source->ensurePolished();
    return style_source->sizeHint();
}

QRect AppletDelegate::button_rect(const QRect &row, int position) const
{
    const QSize size = button_size();
    const int right = row.right() + 1 - position * (size.width() + kButtonGap);
    return QRect(QPoint(right - size.width(), row.center().y() - size.height() / 2), size);
}

AppletDelegate::Action AppletDelegate::hit_test(const QModelIndex &index, const QRect &row, const QPoint &pos) const
{
    const QList<Action> list = actions(index);
    for (int i = 0; i < list.size(); ++i) {
        if (button_rect(row, i).contains(pos))
            return list.at(i);
    }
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

    const QList<Action> list = actions(index);
    for (int i = 0; i < list.size(); ++i) {
        const Action action = list.at(i);
        const QIcon &icon = action == Action::Settings ? gear_icon : action == Action::Move ? move_icon : remove_icon;
        draw_button(painter, button_rect(option.rect, i), icon,
                    hovered_row == index && hovered_action == action,
                    pressed_row == index && pressed_action == action);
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
                    emit gearClicked(index.data(InstanceIdRole).toString());
                else if (hit == Action::Move)
                    emit moveClicked(index.data(InstanceIdRole).toString(), me->globalPosition().toPoint());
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
        if (hit == Action::Move) {
            QToolTip::showText(event->globalPos(), tr("Move %1 to another panel").arg(name), view);
            return true;
        }
        if (hit == Action::Remove) {
            QToolTip::showText(event->globalPos(), tr("Remove %1").arg(name), view);
            return true;
        }
    }
    return QStyledItemDelegate::helpEvent(event, view, option, index);
}

settings_page *PanelSettings::create_page(const panel_page_context &context)
{
    auto *page = new settings_page(context.path);
    if (context.panel_id.isEmpty())
        new PanelListPage(page);
    else
        new PanelPage(page, context.panel_id);
    return page;
}

PanelSizeSlider::PanelSizeSlider(const QString &sliderName, const QString &valueName, QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    slider = new QSlider(Qt::Horizontal);
    slider->setObjectName(sliderName);
    slider->setRange(panelconfig::min_size, panelconfig::max_size);
    slider->setSingleStep(5);
    slider->setPageStep(25);
    slider->setMinimumWidth(220);

    value_label = new QLabel;
    value_label->setObjectName(valueName);
    value_label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    value_label->setMinimumWidth(44);

    layout->addWidget(slider, 1);
    layout->addWidget(value_label);

    throttle = new QTimer(this);
    throttle->setSingleShot(true);
    throttle->setInterval(kLiveThrottleMs);
    connect(throttle, &QTimer::timeout, this, [this] {
        if (pending_value >= 0) {
            const int val = pending_value;
            pending_value = -1;
            emit liveChanged(val);
        }
    });

    connect(slider, &QSlider::sliderPressed, this, [this] { dragging = true; });
    connect(slider, &QSlider::sliderMoved, this, [this](int val) {
        updateLabel(val);
        pending_value = val;
        if (!throttle->isActive())
            throttle->start();
    });
    connect(slider, &QSlider::sliderReleased, this, [this] {
        dragging = false;
        throttle->stop();
        pending_value = -1;
        updateLabel(slider->value());
        emit committed(slider->value());
    });
    connect(slider, &QSlider::valueChanged, this, [this](int val) {
        updateLabel(val);
        if (!dragging)
            emit committed(val);
    });

    setValue(panelconfig::default_size);
}

int PanelSizeSlider::value() const
{
    return slider->value();
}

void PanelSizeSlider::setValue(int percent)
{
    const int clamped = std::clamp(percent, panelconfig::min_size, panelconfig::max_size);
    const QSignalBlocker blocker(slider);
    slider->setValue(clamped);
    updateLabel(clamped);
}

void PanelSizeSlider::hideEvent(QHideEvent *event)
{
    if (dragging) {
        dragging = false;
        throttle->stop();
        pending_value = -1;
        emit committed(slider->value());
    }
    QWidget::hideEvent(event);
}

void PanelSizeSlider::updateLabel(int percent)
{
    value_label->setText(QStringLiteral("%1%").arg(percent));
}

PanelPage::PanelPage(settings_page *page, const QString &panel_id)
    : QObject(page), page(page), panel_id(panel_id)
{
    binder = new SettingsBinder(QStringLiteral("Forest"), QStringLiteral("Panel"), panel_id, this);
    binder->set_callback([this] {
        forestbus::callAsync(forestbus::panel, QStringLiteral("reload"));
        update_panels();
        emit this->page->panels_changed(); // they're named after their edges
    });
    connect(page, &settings_page::opened, binder, &SettingsBinder::load);
    connect(page, &settings_page::opened, this, &PanelPage::load_applets);
    connect(page, &settings_page::opened, this, &PanelPage::load_sizes);

    auto *behavior_group = new settings_widget_group(QStringLiteral("Behavior"));
    page->add_child(behavior_group);

    position_select = new QComboBox();
    position_select->setObjectName(QStringLiteral("panelPosition"));
    position_select->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    position_select->setPlaceholderText(tr("No free edge"));
    for (Qt::Edge edge : panelconfig::edges)
        position_select->addItem(panelconfig::positionFromEdge(edge), int(edge));
    connect(position_select, &QComboBox::currentIndexChanged, this, [this, panel_id] {
        const auto edge = Qt::Edge(position_select->currentData().toInt());
        binder->changed(position_select, [panel_id, edge](QSettings &settings) {
            settings.endGroup(); // the swapped panel has another one
            panelconfig::moveToEdge(settings, panel_id, edge);
            settings.beginGroup(panel_id);
        });
    });
    behavior_group->add_child(new settings_widget(QStringLiteral("Position"), QString(), position_select));

    length_select = new QComboBox();
    length_select->setObjectName(QStringLiteral("panelLength"));
    length_select->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    length_select->addItem(tr("Full width") /* or height, see update_panels() */, QLatin1String(panelconfig::length_full));
    length_select->addItem(tr("Fit contents"), QLatin1String(panelconfig::length_contents));
    binder->bind(length_select, panelconfig::length, panelconfig::length_default, SettingsBinder::item_data(length_select));
    connect(length_select, &QComboBox::currentIndexChanged, this, &PanelPage::update_alignment);
    behavior_group->add_child(new settings_widget(tr("Length"), QString(), length_select));

    alignment_select = new QComboBox();
    alignment_select->setObjectName(QStringLiteral("panelAlignment"));
    alignment_select->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    alignment_select->addItem(tr("Left"), QLatin1String(panelconfig::alignment_start));
    alignment_select->addItem(tr("Center"), QLatin1String(panelconfig::alignment_center));
    alignment_select->addItem(tr("Right"), QLatin1String(panelconfig::alignment_end));
    binder->bind(alignment_select, panelconfig::alignment, panelconfig::alignment_default,
                 SettingsBinder::item_data(alignment_select));
    alignment_row = new settings_widget(tr("Alignment"), QString(), alignment_select);
    behavior_group->add_child(alignment_row);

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

    auto *size_group = new settings_widget_group(tr("Size"));
    page->add_child(size_group);

    use_global_size = new QCheckBox();
    use_global_size->setObjectName(QStringLiteral("panelUseGlobalSize"));
    size_group->add_child(new settings_widget(tr("Use global size"), QString(), use_global_size));

    size_slider = new PanelSizeSlider(QStringLiteral("panelSizeSlider"), QStringLiteral("panelSizeValue"));
    size_slider->setObjectName(QStringLiteral("panelSizeControl"));
    size_group->add_child(new settings_widget(tr("Size"), QString(), size_slider));

    auto_text_size = new QCheckBox();
    auto_text_size->setObjectName(QStringLiteral("panelAutoTextSize"));
    auto_text_row = new settings_widget(tr("Automatic text size"), QString(), auto_text_size);
    size_group->add_child(auto_text_row);

    text_size_slider = new PanelSizeSlider(QStringLiteral("panelTextSizeSlider"), QStringLiteral("panelTextSizeValue"));
    text_size_slider->setObjectName(QStringLiteral("panelTextSizeControl"));
    size_group->add_child(new settings_widget(tr("Text size"), QString(), text_size_slider));

    connect(use_global_size, &QCheckBox::toggled, this, [this](bool useGlobal) {
        QSettings forestSettings(QStringLiteral("Forest"), QStringLiteral("Forest"));
        const panelconfig::PanelScale global = panelconfig::readGlobalScale(forestSettings);
        size_slider->setVisible(!useGlobal);
        auto_text_row->set_description(useGlobal ? tr("Follows the global setting") : tr("Follows the panel size"));
        if (useGlobal) {
            size_slider->setValue(global.uiPercent);
            if (auto_text_size->isChecked())
                text_size_slider->setValue(global.textPercent);
            save_size(use_global_size, panelconfig::size, std::nullopt);
        } else {
            size_slider->setValue(global.uiPercent);
            if (auto_text_size->isChecked())
                text_size_slider->setValue(size_slider->value());
            save_size(use_global_size, panelconfig::size, size_slider->value());
        }
    });
    connect(size_slider, &PanelSizeSlider::liveChanged, this, [this](int percent) {
        if (auto_text_size->isChecked())
            text_size_slider->setValue(percent);
        write_size_live(panelconfig::size, percent);
    });
    connect(size_slider, &PanelSizeSlider::committed, this, [this](int percent) {
        if (auto_text_size->isChecked())
            text_size_slider->setValue(percent);
        save_size(size_slider, panelconfig::size, percent);
    });
    connect(auto_text_size, &QCheckBox::toggled, this, [this](bool autoText) {
        text_size_slider->setVisible(!autoText);
        if (autoText) {
            QSettings forestSettings(QStringLiteral("Forest"), QStringLiteral("Forest"));
            const panelconfig::PanelScale global = panelconfig::readGlobalScale(forestSettings);
            text_size_slider->setValue(use_global_size->isChecked() ? global.textPercent : size_slider->value());
            save_size(auto_text_size, panelconfig::text_size, std::nullopt);
        } else {
            QSettings forestSettings(QStringLiteral("Forest"), QStringLiteral("Forest"));
            const panelconfig::PanelScale global = panelconfig::readGlobalScale(forestSettings);
            text_size_slider->setValue(use_global_size->isChecked() ? global.textPercent : size_slider->value());
            save_size(auto_text_size, panelconfig::text_size, text_size_slider->value());
        }
    });
    connect(text_size_slider, &PanelSizeSlider::liveChanged, this, [this](int percent) {
        write_size_live(panelconfig::text_size, percent);
    });
    connect(text_size_slider, &PanelSizeSlider::committed, this, [this](int percent) {
        save_size(text_size_slider, panelconfig::text_size, percent);
    });

    auto *applets_group = new settings_widget_group(QStringLiteral("Applets"));
    page->add_child(applets_group);

    applet_list_w = new ListWidget;
    applet_list_w->setObjectName(QStringLiteral("appletList"));
    applet_list_w->setDragDropMode(QAbstractItemView::InternalMove);
    delegate = new AppletDelegate(applet_list_w);
    connect(delegate, &AppletDelegate::gearClicked, page,
            [page, panel_id](const QString &id) { emit page->open_requested(panelpages::appletPath(panel_id, id)); });
    connect(delegate, &AppletDelegate::moveClicked, this, &PanelPage::show_move_menu);
    connect(delegate, &AppletDelegate::removeClicked, this, &PanelPage::confirm_remove);
    applet_list_w->setItemDelegate(delegate);

    reorder_listener = new ReorderListener(applet_list_w);
    connect(reorder_listener, &ReorderListener::reordered, this, [this] { save_applets(); });
    applet_list_w->installEventFilter(reorder_listener);
    applets_group->add_child(new settings_widget(QString(), QString(), applet_list_w));

    auto *add_button = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), tr("Add..."));
    add_menu = new QMenu(add_button);
    connect(add_menu, &QMenu::aboutToShow, this, &PanelPage::populate_add_menu);
    add_button->setMenu(add_menu);
    applets_group->add_child(new settings_widget(tr("Add applet"), QString(), add_button));
    move_menu = new QMenu(applet_list_w);
    move_menu->setObjectName(QStringLiteral("moveAppletMenu"));

    load_applets();
    load_sizes();
}

void PanelPage::load_sizes()
{
    QSettings forestSettings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    forestSettings.sync();
    const panelconfig::PanelScale global = panelconfig::readGlobalScale(forestSettings);

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    settings.sync();
    settings.beginGroup(panel_id);
    const std::optional<int> ownSize = panelconfig::readSize(settings, panelconfig::size);
    const std::optional<int> ownTextSize = panelconfig::readSize(settings, panelconfig::text_size);
    settings.endGroup();

    const bool useGlobal = !ownSize.has_value();
    const bool autoText = !ownTextSize.has_value();

    const QSignalBlocker b1(use_global_size);
    const QSignalBlocker b2(auto_text_size);
    const QSignalBlocker b3(size_slider);
    const QSignalBlocker b4(text_size_slider);

    use_global_size->setChecked(useGlobal);
    size_slider->setValue(ownSize.value_or(global.uiPercent));
    size_slider->setVisible(!useGlobal);

    auto_text_size->setChecked(autoText);
    auto_text_row->set_description(useGlobal ? tr("Follows the global setting") : tr("Follows the panel size"));
    text_size_slider->setValue(ownTextSize.value_or(ownSize.value_or(global.textPercent)));
    text_size_slider->setVisible(!autoText);
}

void PanelPage::write_size_live(const char *key, int percent)
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    settings.setValue(panel_id + QLatin1Char('/') + QLatin1String(key), percent);
    settings.sync();
    if (settings.status() == QSettings::NoError)
        forestbus::callAsync(forestbus::panel, QStringLiteral("reload"));
}

void PanelPage::save_size(QWidget *row, const char *key, std::optional<int> percent)
{
    binder->changed(row, [key, percent](QSettings &settings) {
        if (percent)
            settings.setValue(QLatin1String(key), *percent);
        else
            settings.remove(QLatin1String(key));
    });
}

void PanelPage::scan_catalog()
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
            displayName,
            info->value(QStringLiteral("settings")).toBool(),
            info->value(QStringLiteral("multiple")).toBool(),
        });
    }
}

void PanelPage::populate_add_menu()
{
    if (!add_menu)
        return;
    scan_catalog();
    add_menu->clear();

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    QSet<QString> used;
    for (const panelconfig::PluginEntry &entry : panelconfig::allApplets(panelconfig::readPanels(settings)))
        used.insert(entry.name);

    QStringList names = catalog.keys();
    std::sort(names.begin(), names.end(), [this](const QString &a, const QString &b) {
        return catalog[a].displayName.localeAwareCompare(catalog[b].displayName) < 0;
    });

    for (const QString &name : std::as_const(names)) {
        QAction *action = add_menu->addAction(catalog[name].displayName, this, [this, name] { add_applet(name); });
        action->setEnabled(catalog[name].multiple || !used.contains(name));
    }
    if (!names.isEmpty())
        add_menu->addSeparator();
    add_menu->addAction(tr("Separator"), this, [this] {
        add_applet(QLatin1String(panelconfig::separator_name));
    });
    add_menu->addAction(tr("Stretcher"), this, [this] {
        add_applet(QLatin1String(panelconfig::stretcher_name));
    });
}

void PanelPage::append_row(const panelconfig::PluginEntry &entry)
{
    auto *item = new QListWidgetItem;
    item->setData(AppletDelegate::HasSettingsRole, catalog.value(entry.name).hasSettings);
    item->setData(AppletDelegate::AppletNameRole, entry.name);
    item->setData(AppletDelegate::InstanceIdRole, entry.id);
    applet_list_w->addItem(item);
}

void PanelPage::update_titles()
{
    const QList<panelconfig::PluginEntry> applets = listed_applets();
    for (int i = 0; i < applets.size(); ++i) {
        const QString &name = applets.at(i).name;
        QString title;
        if (name == QLatin1String(panelconfig::separator_name)) {
            title = tr("Separator");
        } else if (name == QLatin1String(panelconfig::stretcher_name)) {
            title = tr("Stretcher");
        } else {
            // Unresolvable rows are kept so saving doesn't silently drop them.
            title = panelpages::appletTitle(
                catalog.contains(name) ? catalog.value(name).displayName : tr("%1 (unavailable)").arg(name),
                applets, i);
        }
        applet_list_w->item(i)->setText(title);
    }
    update_alignment();
}

void PanelPage::update_alignment()
{
    const QList<panelconfig::PluginEntry> applets = listed_applets();
    const bool stretched = length_select->currentData().toString() == QLatin1String(panelconfig::length_full)
        && std::any_of(applets.cbegin(), applets.cend(), [](const panelconfig::PluginEntry &entry) {
               return entry.name == QLatin1String(panelconfig::stretcher_name);
           });
    alignment_select->setEnabled(!stretched);
    alignment_row->set_description(stretched ? tr("The stretcher fills the free space") : QString());
}

void PanelPage::load_applets()
{
    QSignalBlocker listBlocker(applet_list_w);
    QSignalBlocker reorderBlocker(reorder_listener);
    applet_list_w->clear();
    scan_catalog();

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    for (const panelconfig::PanelEntry &panel : panelconfig::readPanels(settings)) {
        if (panel.id != panel_id)
            continue;
        for (const panelconfig::PluginEntry &entry : panel.applets)
            append_row(entry);
    }
    update_titles();
    update_panels();
}

void PanelPage::update_panels()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    const QList<panelconfig::PanelEntry> panels = panelconfig::readPanels(settings);
    delegate->set_can_move(panels.size() > 1);

    const QSignalBlocker blocker(position_select);
    int current = -1;
    bool shown = false;
    for (const panelconfig::PanelEntry &panel : panels) {
        if (panel.id == panel_id && panel.edge) {
            shown = true;
            current = position_select->findData(int(*panel.edge));
        }
    }
    for (int i = 0; i < position_select->count(); ++i) {
        const auto edge = Qt::Edge(position_select->itemData(i).toInt());
        QString text = panelconfig::positionFromEdge(edge);
        for (const panelconfig::PanelEntry &panel : panels) {
            if (panel.id != panel_id && panel.edge == edge)
                text = tr("%1 (swaps the panels)").arg(text);
        }
        position_select->setItemText(i, text);
    }
    position_select->setCurrentIndex(current);
    const bool vertical = shown && panelOrientation(Qt::Edge(position_select->currentData().toInt())) == Qt::Vertical;
    length_select->setItemText(0, vertical ? tr("Full height") : tr("Full width"));
    alignment_select->setItemText(0, vertical ? tr("Top") : tr("Left"));
    alignment_select->setItemText(2, vertical ? tr("Bottom") : tr("Right"));
    position_select->setEnabled(shown); // a panel without an edge has nothing to swap
}

void PanelPage::add_applet(const QString &name)
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    QSet<QString> usedIds;
    for (const panelconfig::PluginEntry &entry : panelconfig::allApplets(panelconfig::readPanels(settings)))
        usedIds.insert(entry.id);
    {
        QSignalBlocker reorderBlocker(reorder_listener);
        append_row({name, panelconfig::makeNewInstanceId(name, usedIds)});
    }
    save_applets();
}

void PanelPage::confirm_remove(int row)
{
    const QListWidgetItem *item = applet_list_w->item(row);
    if (!item)
        return;
    const QString id = item->data(AppletDelegate::InstanceIdRole).toString();
    if (!QFile::exists(panelconfig::instanceFile(id))) {
        remove_applet(id);
        return;
    }
    ask(applet_list_w, tr("Remove Applet"), tr("Remove %1 and its settings?").arg(item->text()), this,
        [this, id] { remove_applet(id); });
}

void PanelPage::remove_applet(const QString &id)
{
    for (int row = 0; row < applet_list_w->count(); ++row) {
        if (applet_list_w->item(row)->data(AppletDelegate::InstanceIdRole).toString() != id)
            continue;
        {
            QSignalBlocker reorderBlocker(reorder_listener);
            delete applet_list_w->takeItem(row);
        }
        save_applets({id});
        return;
    }
}

QList<panelconfig::PluginEntry> PanelPage::listed_applets() const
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
    return entries;
}

void PanelPage::show_move_menu(const QString &id, const QPoint &global_pos)
{
    move_menu->clear();
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    for (const panelconfig::PanelEntry &panel : panelpages::ordered(panelconfig::readPanels(settings))) {
        const QString target = panel.id;
        if (target != panel_id)
            move_menu->addAction(tr("Move to %1").arg(panelpages::panelTitle(panel)), this,
                                 [this, id, target] { move_applet(id, target); });
    }
    if (!move_menu->isEmpty())
        move_menu->popup(global_pos);
}

void PanelPage::move_applet(const QString &id, const QString &to_panel)
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    const QList<panelconfig::PanelEntry> panels = panelconfig::readPanels(settings);
    const auto target = std::find_if(panels.cbegin(), panels.cend(),
                                     [&to_panel](const panelconfig::PanelEntry &panel) { return panel.id == to_panel; });
    QList<panelconfig::PluginEntry> applets = listed_applets();
    const auto applet = std::find_if(applets.cbegin(), applets.cend(),
                                     [&id](const panelconfig::PluginEntry &entry) { return entry.id == id; });
    if (target == panels.cend() || applet == applets.cend())
        return;

    const int row = applet - applets.cbegin();
    panelconfig::writeApplets(settings, to_panel, target->applets + QList{*applet});
    applets.removeAt(row);
    panelconfig::writeApplets(settings, panel_id, applets);
    {
        QSignalBlocker reorderBlocker(reorder_listener);
        delete applet_list_w->takeItem(row);
    }
    update_titles();
    apply(page, settings, applet_list_w);
}

void PanelPage::save_applets(const QStringList &removed_ids)
{
    update_titles();
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    panelconfig::writeApplets(settings, panel_id, listed_applets());
    apply(page, settings, applet_list_w, removed_ids);
}

PanelListPage::PanelListPage(settings_page *page) : QObject(page), page(page)
{
    connect(page, &settings_page::opened, this, &PanelListPage::load);

    auto *group = new settings_widget_group;
    page->add_child(group);

    list = new ListWidget;
    list->setObjectName(QStringLiteral("panelList"));
    delegate = new AppletDelegate(list);
    list->setItemDelegate(delegate);
    const auto open = [page](const QString &id) { emit page->open_requested(panelpages::panelPath(id)); };
    connect(delegate, &AppletDelegate::gearClicked, page, open);
    connect(list, &QListWidget::itemActivated, page, [open](const QListWidgetItem *item) {
        open(item->data(AppletDelegate::InstanceIdRole).toString());
    });
    connect(delegate, &AppletDelegate::removeClicked, this, &PanelListPage::confirm_remove);
    group->add_child(new settings_widget(QString(), QString(), list));

    add_button = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), tr("Add"));
    add_button->setObjectName(QStringLiteral("addPanel"));
    connect(add_button, &QPushButton::clicked, this, &PanelListPage::add_panel);
    group->add_child(new settings_widget(tr("Add panel"), tr("Each screen edge can have one"), add_button));

    load();
}

void PanelListPage::load()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    const QList<panelconfig::PanelEntry> panels = panelpages::ordered(panelconfig::readPanels(settings));
    list->clear();
    for (const panelconfig::PanelEntry &panel : panels) {
        auto *item = new QListWidgetItem(panelpages::panelTitle(panel));
        item->setData(AppletDelegate::HasSettingsRole, true);
        item->setData(AppletDelegate::InstanceIdRole, panel.id);
        list->addItem(item);
    }
    delegate->set_can_remove(panels.size() > 1);
    add_button->setEnabled(panelconfig::freeEdge(panels).has_value());
}

void PanelListPage::add_panel()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    const QString id = panelconfig::addPanel(settings);
    if (!id.isEmpty() && apply(page, settings, add_button))
        emit page->open_requested(panelpages::panelPath(id));
}

void PanelListPage::confirm_remove(int row)
{
    const QListWidgetItem *item = list->item(row);
    if (!item)
        return;
    const QString id = item->data(AppletDelegate::InstanceIdRole).toString();
    ask(list, tr("Remove Panel"), tr("Remove the %1, its applets and their settings?").arg(item->text().toLower()), this,
        [this, id] { remove_panel(id); });
}

void PanelListPage::remove_panel(const QString &id)
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    const QList<panelconfig::PanelEntry> panels = panelconfig::readPanels(settings);
    if (panels.size() < 2)
        return;
    QStringList removed_ids;
    for (const panelconfig::PanelEntry &panel : panels) {
        for (const panelconfig::PluginEntry &entry : panel.id == id ? panel.applets : QList<panelconfig::PluginEntry>())
            removed_ids.append(entry.id);
    }
    panelconfig::removePanel(settings, id);
    apply(page, settings, list, removed_ids);
    load();
}
