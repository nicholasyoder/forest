// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbarapplet.h"

#include "appindex.h"
#include "panelanchor.h"
#include "taskbarbutton.h"
#include "taskbarconfig.h"
#include "taskbarmodel.h"
#include "topleveltracker.h"
#include "xdgactivation.h"

#include <QBoxLayout>
#include <QSettings>

#include <algorithm>

namespace {

QBoxLayout::Direction direction(Qt::Orientation orientation)
{
    return orientation == Qt::Vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
}

} // namespace

TaskbarApplet::TaskbarApplet(TaskbarModel *model, TaskbarView::Filter isHere, const PanelAppletContext &context,
                             QWidget *parent)
    : QWidget(parent), m_model(model), m_view(new TaskbarView(model, std::move(isHere), this)),
      m_edge(context.panelEdge), m_layout(new QBoxLayout(direction(context.orientation), this))
{
    XdgActivation::instance(); // binds asynchronously; must be ready by the first launch

    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);
    m_layout->addStretch(1);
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
}

void TaskbarApplet::reloadSettings()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Taskbar"));
    settings.sync();
    m_maxButtonSize = settings.value(taskbarconfig::maxbuttonsize, taskbarconfig::maxbuttonsize_default).toInt();
    for (TaskbarButton *button : std::as_const(m_buttons))
        button->setMaximumTitledWidth(m_maxButtonSize);
    m_view->setShowElsewhere(
        settings.value(taskbarconfig::showelsewhere, taskbarconfig::showelsewhere_default).toBool());
}

void TaskbarApplet::onPanelEdgeChanged(Qt::Edge edge, Qt::Orientation orientation)
{
    m_edge = edge;
    m_layout->setDirection(direction(orientation));
    for (TaskbarButton *button : std::as_const(m_buttons))
        button->setEdge(edge);
    updateGeometry();
}

QWidget *TaskbarApplet::contextMenuAnchor(QWidget *target)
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
    panelOrientation(m_edge) == Qt::Vertical ? size.setHeight(0) : size.setWidth(0);
    return size;
}

QSize TaskbarApplet::minimumSizeHint() const
{
    QSize size = m_layout->minimumSize();
    panelOrientation(m_edge) == Qt::Vertical ? size.setHeight(0) : size.setWidth(0);
    return size;
}

void TaskbarApplet::syncButtons()
{
    struct Entry
    {
        const TaskbarGroup *group;
        const TaskbarItem *item; // null for a pin without windows here
        TaskbarButton *button = nullptr;
    };
    const QList<TaskbarGroup> groups = m_view->groups();
    QList<Entry> entries;
    for (const TaskbarGroup &group : groups) {
        if (!group.isRunning())
            entries.append(Entry{&group, nullptr});
        for (const TaskbarItem &item : group.windows)
            entries.append(Entry{&group, &item});
    }

    QList<TaskbarButton *> spare = m_buttons;
    const auto take = [&spare](const auto &matches) {
        const auto it = std::find_if(spare.begin(), spare.end(), matches);
        TaskbarButton *button = it == spare.end() ? nullptr : *it;
        if (button)
            spare.erase(it);
        return button;
    };
    // Windows keep their buttons. Then an app's spare one is reused, so a pin
    // turns into its first window's button and back.
    for (Entry &entry : entries) {
        if (entry.item)
            entry.button = take([&](TaskbarButton *b) { return b->target() == entry.item->window; });
    }
    for (Entry &entry : entries) {
        if (!entry.button)
            entry.button = take([&](TaskbarButton *b) { return b->key() == entry.group->key; });
        if (!entry.button)
            entry.button = createButton();
    }

    for (TaskbarButton *button : std::as_const(spare)) {
        button->setTarget(nullptr);
        m_layout->removeWidget(button);
        button->hide();
        button->deleteLater(); // we may be inside one of its events
    }

    m_buttons.clear();
    for (const Entry &entry : std::as_const(entries)) {
        TaskbarButton *button = entry.button;
        const TaskbarGroup &group = *entry.group;
        if (button->key() != group.key) {
            button->setKey(group.key);
            button->setIcon(m_model->icon(group.key));
        }
        button->setTarget(entry.item ? entry.item->window : group.mruWindow);

        TaskbarButtonState state;
        state.pinned = group.pinned;
        state.elsewhere = group.elsewhere;
        if (entry.item) {
            state.running = true;
            state.windows = 1;
            state.active = entry.item->active;
            state.minimized = entry.item->minimized;
        }
        button->setState(state);

        const int index = m_buttons.size();
        if (m_layout->indexOf(button) != index) {
            m_layout->removeWidget(button);
            m_layout->insertWidget(index, button);
        }
        m_buttons.append(button);
    }

    if (m_menu.isVisible() && (!m_menuButton || m_menuButton->target() != m_menuWindow))
        m_menu.close();
}

TaskbarButton *TaskbarApplet::createButton()
{
    auto *button = new TaskbarButton(this);
    button->setEdge(m_edge);
    button->setMaximumTitledWidth(m_maxButtonSize);
    connect(button, &TaskbarButton::clicked, this, [this, button] { click(button); });
    connect(button, &TaskbarButton::middleClicked, this, [this, button] { launch(button); });
    connect(button, &TaskbarButton::menuRequested, this, [this, button] { showWindowMenu(button); });
    return button;
}

void TaskbarApplet::updateIcons()
{
    for (TaskbarButton *button : std::as_const(m_buttons))
        button->setIcon(m_model->icon(button->key()));
}

void TaskbarApplet::click(TaskbarButton *button)
{
    if (TaskbarWindow *window = button->target())
        window->activate();
    else
        launch(button);
}

void TaskbarApplet::launch(TaskbarButton *button)
{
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

    m_menuButton = button;
    m_menuWindow = button->target();
    m_menu.clear();
    m_workspaceMenu.clear();

    const QPointer<TaskbarWindow> window = m_menuWindow;
    if (m_workspaces && m_workspaces->canMoveWindows()) {
        m_menu.addMenu(&m_workspaceMenu);
        for (int i = 0; i < m_workspaces->count(); ++i) {
            m_workspaceMenu.addAction(tr("Workspace %1").arg(i + 1), this, [this, window, i] {
                if (window)
                    m_workspaces->moveWindow(window->identifier(), i);
            });
        }
    }
    const auto add = [&](const char *icon, const QString &text, void (*run)(TaskbarWindow *)) {
        m_menu.addAction(QIcon::fromTheme(QLatin1String(icon)), text, this, [window, run] {
            if (window)
                run(window);
        });
    };
    add("arrow-up", tr("Raise"), [](TaskbarWindow *w) { w->activate(); });
    add("arrow-up-double", tr("Maximize"), [](TaskbarWindow *w) { w->setMaximized(true); });
    add("arrow-down", tr("Demaximize"), [](TaskbarWindow *w) { w->setMaximized(false); });
    add("arrow-down-double", tr("Minimize"), [](TaskbarWindow *w) { w->minimize(); });
    add("window-close", tr("Close"), [](TaskbarWindow *w) { w->requestClose(); });

    m_menu.setMinimumWidth(button->width());
    popupMenuOnLauncher(&m_menu, button, CenteredOnWidget);
}
