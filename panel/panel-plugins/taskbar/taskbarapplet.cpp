// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbarapplet.h"

#include "appindex.h"
#include "launcherentries.h"
#include "panelanchor.h"
#include "panelconfig.h"
#include "panelseparator.h"
#include "taskbarbutton.h"
#include "taskbarconfig.h"
#include "taskbarmodel.h"
#include "taskbarpreview.h"
#include "topleveltracker.h"
#include "xdgactivation.h"

#include <QBoxLayout>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileInfo>
#include <QHash>
#include <QMimeData>
#include <QSettings>

#include <algorithm>

namespace {

constexpr int raiseDelay = 600;
constexpr int minimumLength = 40;

QBoxLayout::Direction direction(Qt::Orientation orientation)
{
    return orientation == Qt::Vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
}

TaskbarView::OpenPins openPinsMode(const QString &value)
{
    if (value == QLatin1String(taskbarconfig::openpins_slide))
        return TaskbarView::OpenPins::Slide;
    if (value == QLatin1String(taskbarconfig::openpins_inplace))
        return TaskbarView::OpenPins::InPlace;
    return TaskbarView::OpenPins::Separate;
}

TaskbarView::Elsewhere elsewhereMode(const QString &value)
{
    if (value == QLatin1String(taskbarconfig::elsewhere_pins))
        return TaskbarView::Elsewhere::OnPins;
    if (value == QLatin1String(taskbarconfig::elsewhere_show))
        return TaskbarView::Elsewhere::Show;
    return TaskbarView::Elsewhere::Hide;
}

// Empty unless everything dragged is a pinnable .desktop file.
QStringList pinnableFiles(const QMimeData *data, const TaskbarModel *model)
{
    QStringList files;
    for (const QUrl &url : data->urls()) {
        const QString file = url.toLocalFile();
        if (!model->canPin(file))
            return {};
        files.append(file);
    }
    return files;
}

// Menu text for each file; same names are told apart by their directory.
QStringList fileLabels(const QStringList &paths, const QFontMetrics &metrics)
{
    const int width = metrics.averageCharWidth() * 40;
    const auto text = [&](const QString &name) {
        // Tabs and newlines would break up the item.
        return metrics.elidedText(name.simplified(), Qt::ElideMiddle, width)
            .replace(QLatin1Char('&'), QLatin1String("&&"));
    };
    QHash<QString, int> uses;
    for (const QString &path : paths)
        ++uses[QFileInfo(path).fileName()];
    QStringList labels;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        labels.append(text(info.fileName()));
        if (uses.value(info.fileName()) > 1)
            labels.last() = TaskbarApplet::tr("%1 — %2").arg(labels.last(), text(info.dir().dirName()));
    }
    return labels;
}

} // namespace

TaskbarApplet::TaskbarApplet(TaskbarModel *model, TaskbarView::Filter isHere, const PanelAppletContext &context,
                             QWidget *parent, LauncherEntries *entries)
    : QWidget(parent), m_model(model), m_entries(entries), m_view(new TaskbarView(model, std::move(isHere), this)),
      m_edge(context.panelEdge), m_scale(context.panelScale), m_layout(new QBoxLayout(direction(context.orientation), this)),
      m_separator(new PanelSeparator(this)), m_preview(new TaskbarPreview(this))
{
    XdgActivation::instance(); // binds asynchronously; must be ready by the first launch

    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);
    m_layout->addStretch(1);
    m_separator->hide();
    setAcceptDrops(true);
    m_raiseTimer.setSingleShot(true);
    m_raiseTimer.setInterval(raiseDelay);
    connect(&m_raiseTimer, &QTimer::timeout, this, [this] {
        if (m_raiseButton->isRunning() && m_raiseButton->target())
            m_raiseButton->target()->activate();
    });
    m_workspaceMenu.setTitle(tr("Move to workspace"));
    m_workspaceMenu.setIcon(QIcon::fromTheme(QStringLiteral("window-next")));

    if (context.toplevelTracker) {
        m_workspaces = context.toplevelTracker->workspaces();
        connect(context.toplevelTracker, &ToplevelTracker::workspaceMembershipChanged, m_view, &TaskbarView::refresh);
    }
    if (context.appIndex)
        connect(context.appIndex, &AppIndex::changed, this, &TaskbarApplet::updateIcons);

    reloadSettings();
    syncButtons();
    connect(m_view, &TaskbarView::updated, this, &TaskbarApplet::syncButtons);
    if (m_entries)
        connect(m_entries, &LauncherEntries::changed, this, &TaskbarApplet::syncButtons);
}

void TaskbarApplet::reloadSettings()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Taskbar"));
    settings.sync();
    m_groupedSetting = settings.value(taskbarconfig::grouped, taskbarconfig::grouped_default).toBool();
    m_openPins = openPinsMode(settings.value(taskbarconfig::openpins, taskbarconfig::openpins_default).toString());
    m_separatorSetting = settings.value(taskbarconfig::separator, taskbarconfig::separator_default).toBool();
    updateLayout();
    m_maxButtonSize = settings.value(taskbarconfig::maxbuttonsize, taskbarconfig::maxbuttonsize_default).toInt();
    const int scaledMax = scaledMaxButtonSize();
    for (TaskbarButton *button : std::as_const(m_buttons))
        button->setMaximumTitledWidth(scaledMax);
    m_elsewhere = elsewhereMode(settings.value(taskbarconfig::elsewhere, taskbarconfig::elsewhere_default).toString());
    m_view->setElsewhere(m_elsewhere);
    m_preview->setEnabled(
        settings.value(taskbarconfig::showpreviews, taskbarconfig::showpreviews_default).toBool());
    m_preview->setImageWidth(settings.value(taskbarconfig::previewsize, taskbarconfig::previewsize_default).toInt());
    syncButtons(); // for the separator, as the view may not have changed
}

void TaskbarApplet::onPanelEdgeChanged(Qt::Edge edge, Qt::Orientation orientation)
{
    m_edge = edge;
    m_layout->setDirection(direction(orientation));
    for (TaskbarButton *button : std::as_const(m_buttons))
        button->setEdge(edge);
    updateLayout();
    updateGeometry();
}

void TaskbarApplet::onPanelScaleChanged(qreal scale)
{
    if (qFuzzyCompare(m_scale, scale))
        return;
    m_scale = scale;
    const int scaledMax = scaledMaxButtonSize();
    for (TaskbarButton *button : std::as_const(m_buttons))
        button->setMaximumTitledWidth(scaledMax);
    updateGeometry();
}

int TaskbarApplet::scaledMaxButtonSize() const
{
    return panelconfig::scalePx(m_maxButtonSize, m_scale);
}

int TaskbarApplet::scaledMinimumLength() const
{
    return panelconfig::scalePx(minimumLength, m_scale);
}

void TaskbarApplet::updateLayout()
{
    const bool grouped = m_groupedSetting || panelOrientation(m_edge) == Qt::Vertical;
    const bool changed = grouped != m_grouped;
    m_grouped = grouped;
    if (changed)
        m_preview->close();
    m_view->setOpenPins(m_openPins, !grouped);
    if (changed)
        syncButtons();
}

QWidget *TaskbarApplet::contextMenuAnchor(QWidget *target)
{
    return buttonFor(target);
}

void TaskbarApplet::populateContextMenu(QMenu *menu, QWidget *target)
{
    const TaskbarButton *button = buttonFor(target);
    if (!button)
        return;
    const QList<QAction *> actions = appActions(button->key(), menu);
    if (!actions.isEmpty()) {
        QAction *first = menu->actions().value(0);
        menu->insertActions(first, actions);
        menu->insertSeparator(first);
    }
    menu->addSeparator();
    addPinAction(menu, button->key());
}

TaskbarButton *TaskbarApplet::buttonFor(QWidget *target) const
{
    for (TaskbarButton *button : std::as_const(m_buttons)) {
        if (button == target || button->isAncestorOf(target))
            return button;
    }
    return nullptr;
}

QSize TaskbarApplet::sizeHint() const
{
    QSize size = m_layout->sizeHint();
    along(size) = qMax(along(size), scaledMinimumLength());
    return size;
}

QSize TaskbarApplet::minimumSizeHint() const
{
    QSize size = m_layout->minimumSize();
    along(size) = scaledMinimumLength();
    return size;
}

void TaskbarApplet::syncButtons()
{
    struct Entry
    {
        TaskbarGroup group; // with only the button's own windows
        TaskbarButton *button = nullptr;
    };
    const QList<TaskbarGroup> groups = m_view->groups();
    QList<Entry> entries;
    for (const TaskbarGroup &group : groups) {
        if (m_grouped || !group.isRunning()) {
            entries.append(Entry{group});
            continue;
        }
        for (const TaskbarItem &item : group.windows) {
            entries.append(Entry{group});
            entries.last().group.windows = {item};
            entries.last().group.mruWindow = item.window;
        }
    }

    QList<TaskbarButton *> spare = m_buttons;
    const auto take = [&spare](const auto &matches) {
        const auto it = std::find_if(spare.begin(), spare.end(), matches);
        TaskbarButton *button = it == spare.end() ? nullptr : *it;
        if (button)
            spare.erase(it);
        return button;
    };
    const auto reuseByWindow = [&] {
        for (Entry &entry : entries) {
            const QList<TaskbarItem> &windows = entry.group.windows;
            if (!entry.button) {
                entry.button = take([&](TaskbarButton *b) {
                    return std::any_of(windows.cbegin(), windows.cend(),
                                       [b](const TaskbarItem &i) { return b->windows().contains(i.window); });
                });
            }
        }
    };
    const auto reuseByApp = [&] {
        for (Entry &entry : entries) {
            if (!entry.button)
                entry.button = take([&](TaskbarButton *b) { return b->groupId() == entry.group.id; });
        }
    };
    // Labelled windows keep their buttons. Then an app's spare one is reused,
    // so a pin turns into its first window's button and back.
    if (m_grouped) {
        reuseByApp();
        reuseByWindow();
    } else {
        reuseByWindow();
        reuseByApp();
    }
    for (Entry &entry : entries) {
        if (!entry.button)
            entry.button = createButton();
    }

    for (TaskbarButton *button : std::as_const(spare)) {
        button->disconnect(this);
        button->setWindows({});
        button->setTarget(nullptr);
        m_layout->removeWidget(button);
        button->hide();
        button->deleteLater(); // we may be inside one of its events
    }

    // An app's badge, progress and urgency go on one button: its first with a
    // window, or else its pin.
    QHash<QString, const TaskbarButton *> launcherButtons;
    for (const Entry &entry : std::as_const(entries)) {
        if (entry.group.isRunning() && !launcherButtons.contains(entry.group.key))
            launcherButtons.insert(entry.group.key, entry.button);
    }
    for (const Entry &entry : std::as_const(entries)) {
        if (!launcherButtons.contains(entry.group.key))
            launcherButtons.insert(entry.group.key, entry.button);
    }

    // Where the separator goes; -1 for nowhere.
    const qsizetype pins =
        std::count_if(entries.cbegin(), entries.cend(), [](const Entry &e) { return e.group.atPins; });
    const bool separate = m_openPins == TaskbarView::OpenPins::Separate;
    const qsizetype separatorAt = m_separatorSetting && separate && pins > 0 ? pins : -1;
    // Pins that never show a window only light up one at a time, by hovering.
    const bool plainPins = separate
        || (m_openPins == TaskbarView::OpenPins::Slide && m_elsewhere != TaskbarView::Elsewhere::OnPins);
    if (separatorAt < 0)
        m_layout->removeWidget(m_separator);
    m_separator->setVisible(separatorAt >= 0);
    int slot = 0;
    const auto place = [this, &slot](QWidget *widget) {
        if (m_layout->indexOf(widget) != slot) {
            m_layout->removeWidget(widget);
            m_layout->insertWidget(slot, widget);
        }
        ++slot;
    };

    m_buttons.clear();
    for (const Entry &entry : std::as_const(entries)) {
        TaskbarButton *button = entry.button;
        const TaskbarGroup &group = entry.group;
        if (button->key() != group.key) {
            button->setKey(group.key);
            button->setIcon(m_model->icon(group.key));
            button->setAppName(m_model->desktopFile(group.key).name());
        }
        button->setGroupId(group.id);
        QList<TaskbarWindow *> windows;
        for (const TaskbarItem &item : group.windows)
            windows.append(item.window);
        button->setWindows(windows);
        button->setTarget(group.mruWindow);
        button->setGrouped(m_grouped);

        TaskbarButtonState state;
        state.pinned = group.pinned;
        state.running = group.isRunning();
        state.active = group.isActive();
        state.minimized = group.isMinimized();
        state.elsewhere = group.elsewhere;
        state.windows = windows.size();
        const qsizetype next = m_buttons.size() + 1;
        state.gap = !(plainPins && (next < pins || next == separatorAt));
        if (m_entries && launcherButtons.value(group.key) == button) {
            const LauncherState app = m_entries->state(group.key);
            state.urgent = app.urgent;
            state.count = app.count;
            state.progress = app.progress;
        }
        button->setState(state);
        button->setTitleInToolTip(!m_preview->opensFor(windows.size()));

        if (m_buttons.size() == separatorAt)
            place(m_separator);
        place(button);
        m_buttons.append(button);
    }

    if (m_buttons.size() == separatorAt)
        place(m_separator); // no windows after it

    m_preview->sync();
    if (m_dragged && !m_buttons.contains(m_dragged))
        endDrag(false);
    if (m_raiseButton && !m_buttons.contains(m_raiseButton))
        hoverDrag(nullptr);
    if (m_menu.isVisible() && (!m_menuButton || m_menuButton->windows() != m_menuWindows))
        m_menu.close();
}

TaskbarButton *TaskbarApplet::createButton()
{
    auto *button = new TaskbarButton(this);
    button->setEdge(m_edge);
    button->setMaximumTitledWidth(scaledMaxButtonSize());
    connect(button, &TaskbarButton::clicked, this, [this, button] { click(button); });
    connect(button, &TaskbarButton::middleClicked, this, [this, button] { launch(button); });
    connect(button, &TaskbarButton::menuRequested, this, [this, button] { showWindowMenu(button); });
    connect(button, &TaskbarButton::entered, m_preview, [this, button] { m_preview->enter(button); });
    connect(button, &TaskbarButton::left, m_preview, &TaskbarPreview::leave);
    connect(button, &TaskbarButton::dragMoved, this, [this, button](const QPoint &pos) { drag(button, pos); });
    connect(button, &TaskbarButton::dragEnded, this, &TaskbarApplet::endDrag);
    return button;
}

void TaskbarApplet::updateIcons()
{
    for (TaskbarButton *button : std::as_const(m_buttons)) {
        button->setIcon(m_model->icon(button->key()));
        button->setAppName(m_model->desktopFile(button->key()).name());
    }
}

void TaskbarApplet::click(TaskbarButton *button)
{
    m_preview->close();
    TaskbarWindow *window = button->isRunning() ? button->windows().value(0) : button->target();
    if (window)
        window->activate();
    else
        launch(button);
}

void TaskbarApplet::launch(TaskbarButton *button)
{
    m_preview->close();
    const XdgDesktopFile file = m_model->desktopFile(button->key());
    if (!file.isValid())
        return;
    XdgActivation::instance()->request(button);
    XdgActivation::instance()->launch([file] { file.startDetached(); });
}

void TaskbarApplet::showWindowMenu(TaskbarButton *button)
{
    if (menuClosedByLauncherClick(&m_menu, button))
        return;
    m_preview->close();

    m_menuButton = button;
    m_menuWindows = button->windows();
    m_menu.clear();
    m_workspaceMenu.clear();

    const QList<QAction *> actions = appActions(button->key(), &m_menu);
    if (!actions.isEmpty()) {
        m_menu.addActions(actions);
        m_menu.addSeparator();
    }

    const QList<QPointer<TaskbarWindow>> windows(m_menuWindows.cbegin(), m_menuWindows.cend());
    if (m_workspaces && m_workspaces->canMoveWindows()) {
        m_menu.addMenu(&m_workspaceMenu);
        for (int i = 0; i < m_workspaces->count(); ++i) {
            m_workspaceMenu.addAction(tr("Workspace %1").arg(i + 1), this, [this, windows, i] {
                for (const auto &window : windows) {
                    if (window)
                        m_workspaces->moveWindow(window->identifier(), i);
                }
            });
        }
    }
    const auto add = [&](const char *icon, const QString &text, void (*run)(TaskbarWindow *)) {
        m_menu.addAction(QIcon::fromTheme(QLatin1String(icon)), text, this, [windows, run] {
            for (const auto &window : windows) {
                if (window)
                    run(window);
            }
        });
    };
    const bool several = windows.size() > 1;
    if (!several) {
        add("arrow-up", tr("Raise"), [](TaskbarWindow *w) { w->activate(); });
        add("arrow-up-double", tr("Maximize"), [](TaskbarWindow *w) { w->setMaximized(true); });
        add("arrow-down", tr("Demaximize"), [](TaskbarWindow *w) { w->setMaximized(false); });
    }
    add("arrow-down-double", several ? tr("Minimize all") : tr("Minimize"), [](TaskbarWindow *w) { w->minimize(); });
    addPinAction(&m_menu, button->key());
    add("window-close", several ? tr("Close all") : tr("Close"), [](TaskbarWindow *w) { w->requestClose(); });

    m_menu.setMinimumWidth(button->width());
    popupMenuOnLauncher(&m_menu, button, CenteredOnWidget);
}

QList<QAction *> TaskbarApplet::appActions(const QString &key, QMenu *menu)
{
    const XdgDesktopFile file = m_model->desktopFile(key);
    QList<QAction *> actions;
    if (!file.isValid())
        return actions;
    for (const QString &id : file.actions()) {
        const QString name = file.actionName(id);
        if (name.isEmpty())
            continue;
        auto *action = new QAction(QIcon::fromTheme(file.actionIconName(id)),
                                   QString(name).replace(QLatin1Char('&'), QLatin1String("&&")), menu);
        XdgActivation::instance()->watch(action);
        connect(action, &QAction::triggered, this, [file, id] {
            XdgActivation::instance()->launch([file, id] { file.actionActivate(id, {}); });
        });
        actions.append(action);
    }
    if (const QMenu *recent = recentMenu(file, menu))
        actions.append(recent->menuAction());
    return actions;
}

QMenu *TaskbarApplet::recentMenu(const XdgDesktopFile &app, QMenu *menu)
{
    delete m_recentMenu; // clearing a menu leaves its submenus
    const QStringList paths = m_recent.filesFor(app);
    if (paths.isEmpty())
        return nullptr;
    m_recentMenu = new QMenu(tr("Recent files"), menu);
    m_recentMenu->setIcon(QIcon::fromTheme(QStringLiteral("document-open-recent")));
    const QStringList labels = fileLabels(paths, m_recentMenu->fontMetrics());
    for (qsizetype i = 0; i < paths.size(); ++i) {
        QAction *action = m_recentMenu->addAction(labels.at(i));
        XdgActivation::instance()->watch(action);
        const QString argument = RecentFiles::launchArgument(app, paths.at(i));
        connect(action, &QAction::triggered, this, [app, argument] {
            XdgActivation::instance()->launch([app, argument] { app.startDetached(QStringList{argument}); });
        });
    }
    return m_recentMenu;
}

void TaskbarApplet::addPinAction(QMenu *menu, const QString &key)
{
    if (m_model->isPinned(key)) {
        menu->addAction(QIcon::fromTheme(QStringLiteral("window-unpin")), tr("Unpin from Taskbar"), this,
                        [this, key] { m_model->unpin(key); });
    } else if (m_model->desktopFile(key).isValid()) { // not an unmatched window
        menu->addAction(QIcon::fromTheme(QStringLiteral("window-pin")), tr("Pin to Taskbar"), this,
                        [this, key] { m_model->pin(key); });
    }
}

int TaskbarApplet::along(const QPoint &pos) const
{
    return panelOrientation(m_edge) == Qt::Vertical ? pos.y() : pos.x();
}

int &TaskbarApplet::along(QSize &size) const
{
    return panelOrientation(m_edge) == Qt::Vertical ? size.rheight() : size.rwidth();
}

int TaskbarApplet::groupCenter(const QString &id) const
{
    QRect rect;
    for (const TaskbarButton *button : m_buttons) {
        if (button->groupId() == id)
            rect |= button->geometry();
    }
    return along(rect.center());
}

void TaskbarApplet::drag(TaskbarButton *button, const QPoint &pos)
{
    m_dragged = button;
    m_preview->close();
    m_layout->activate(); // geometry may be left over from the last step

    const QList<TaskbarGroup> &groups = m_view->groups();
    const auto group = std::find_if(groups.cbegin(), groups.cend(),
                                    [button](const TaskbarGroup &g) { return g.id == button->groupId(); });
    if (group == groups.cend())
        return;
    int to = group - groups.cbegin();
    while (to + 1 < groups.size() && groupCenter(groups.at(to + 1).id) < along(pos))
        ++to;
    while (to > 0 && groupCenter(groups.at(to - 1).id) > along(pos))
        --to;
    m_view->previewMove(button->groupId(), to);
}

void TaskbarApplet::endDrag(bool save)
{
    m_dragged = nullptr;
    m_view->finishMove(save);
}

void TaskbarApplet::hoverDrag(TaskbarButton *button)
{
    if (button == m_raiseButton)
        return;
    m_raiseButton = button;
    if (button)
        m_raiseTimer.start();
    else
        m_raiseTimer.stop();
}

void TaskbarApplet::dragEnterEvent(QDragEnterEvent *event)
{
    m_preview->close();
    // Never a move: the source would delete the file.
    m_dragPins = event->possibleActions().testFlag(Qt::CopyAction)
        && !pinnableFiles(event->mimeData(), m_model).isEmpty();
    // Accepted even to refuse, as Qt sends no moves after an ignored enter;
    // the move that always follows gives the source its answer.
    event->accept();
}

void TaskbarApplet::dragMoveEvent(QDragMoveEvent *event)
{
    if (m_dragPins) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
        return;
    }
    event->ignore();
    hoverDrag(buttonFor(childAt(event->position().toPoint())));
}

void TaskbarApplet::dragLeaveEvent(QDragLeaveEvent *)
{
    hoverDrag(nullptr);
}

void TaskbarApplet::dropEvent(QDropEvent *event)
{
    hoverDrag(nullptr);
    if (!m_dragPins) {
        event->ignore();
        return;
    }
    QString before;
    for (const TaskbarGroup &group : m_view->groups()) {
        if (group.atPins && groupCenter(group.id) > along(event->position().toPoint())) {
            before = group.key;
            break;
        }
    }
    for (const QString &file : pinnableFiles(event->mimeData(), m_model))
        m_model->pinBefore(file, before);
    event->setDropAction(Qt::CopyAction);
    event->accept();
}
