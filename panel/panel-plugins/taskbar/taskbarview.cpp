// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbarview.h"

#include "taskbarconfig.h"
#include "taskbarmodel.h"
#include "taskbarwindow.h"

#include <QHash>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <utility>

namespace {

int indexOf(const QList<TaskbarGroup> &groups, const QString &key)
{
    const auto it = std::find_if(groups.cbegin(), groups.cend(),
                                 [&key](const TaskbarGroup &g) { return g.key == key; });
    return it == groups.cend() ? -1 : int(it - groups.cbegin());
}

// Keeps a move within the group's own pinned or unpinned section.
int clampMove(const QList<TaskbarGroup> &groups, int from, int to)
{
    const int pins = std::count_if(groups.cbegin(), groups.cend(), [](const TaskbarGroup &g) { return g.pinned; });
    return groups.at(from).pinned ? qBound(0, to, pins - 1) : qBound(pins, to, int(groups.size()) - 1);
}

} // namespace

bool TaskbarItem::operator==(const TaskbarItem &other) const
{
    return window == other.window && active == other.active && minimized == other.minimized;
}

bool TaskbarGroup::isActive() const
{
    return std::any_of(windows.cbegin(), windows.cend(), [](const TaskbarItem &i) { return i.active; });
}

bool TaskbarGroup::isMinimized() const
{
    return isRunning()
        && std::all_of(windows.cbegin(), windows.cend(), [](const TaskbarItem &i) { return i.minimized; });
}

bool TaskbarGroup::operator==(const TaskbarGroup &other) const
{
    return key == other.key && pinned == other.pinned && elsewhere == other.elsewhere
        && windows == other.windows && mruWindow == other.mruWindow;
}

TaskbarView::TaskbarView(TaskbarModel *model, Filter isHere, QObject *parent)
    : QObject(parent), m_model(model), m_isHere(std::move(isHere)),
      m_showElsewhere(taskbarconfig::showelsewhere_default)
{
    connect(m_model, &TaskbarModel::changed, this, &TaskbarView::refresh);
    refresh();
}

void TaskbarView::setShowElsewhere(bool show)
{
    m_showElsewhere = show;
    refresh();
}

void TaskbarView::previewMove(const QString &key, int to)
{
    if (key == m_moveKey && to == m_moveTo)
        return;
    m_moveKey = key;
    m_moveTo = to;
    refresh();
}

void TaskbarView::finishMove(bool save)
{
    const QString key = std::exchange(m_moveKey, {});
    if (save) {
        const QList<TaskbarGroup> unmoved = buildGroups();
        const int from = indexOf(unmoved, key);
        if (from >= 0)
            m_model->moveApp(key, unmoved.at(clampMove(unmoved, from, m_moveTo)).key);
    }
    refresh();
}

void TaskbarView::refresh()
{
    // A slot on our signals may change the model.
    if (m_refreshing) {
        m_refreshAgain = true;
        return;
    }
    m_refreshing = true;
    do {
        m_refreshAgain = false;
        applyGroups(buildGroups());
    } while (m_refreshAgain);
    m_refreshing = false;
}

QList<TaskbarGroup> TaskbarView::buildGroups() const
{
    QList<TaskbarGroup> groups;
    QHash<QString, qsizetype> indexes;
    for (const QString &key : m_model->appKeys()) {
        TaskbarGroup group;
        group.key = key;
        group.pinned = m_model->isPinned(key);
        indexes.insert(key, groups.size());
        groups.append(group);
    }

    QHash<TaskbarWindow *, bool> here; // every window in the model
    for (const TaskbarModel::Window &w : m_model->windows())
        here.insert(w.window, m_isHere(w.window));

    // The window whose button stands for this one: its topmost ancestor here,
    // so a dialog keeps a button if none of its parents have one.
    const auto ownerOf = [&here](TaskbarWindow *window) {
        TaskbarWindow *top = window;
        TaskbarWindow *topHere = here.value(window) ? window : nullptr;
        QSet<TaskbarWindow *> seen{window};
        for (TaskbarWindow *p = window->parentWindow(); p && here.contains(p); p = p->parentWindow()) {
            if (seen.contains(p))
                return window; // cycle: everyone gets their own
            seen.insert(p);
            top = p;
            if (here.value(p))
                topHere = p;
        }
        return topHere ? topHere : top;
    };

    struct Use
    {
        quint64 last = 0;
        bool active = false;
    };
    QHash<TaskbarWindow *, Use> owners;
    for (const TaskbarModel::Window &w : m_model->windows()) {
        Use &use = owners[ownerOf(w.window)];
        use.last = qMax(use.last, w.lastUsed);
        use.active |= w.activated;
    }

    // Ties (never activated) go to the newest window.
    const auto newer = [&owners](TaskbarWindow *window, TaskbarWindow *than) {
        return !than || owners.value(window).last >= owners.value(than).last;
    };
    QHash<QString, TaskbarWindow *> mruElsewhere;
    for (const TaskbarModel::Window &w : m_model->windows()) {
        const auto use = owners.constFind(w.window);
        if (use == owners.cend())
            continue;
        if (here.value(w.window)) {
            TaskbarGroup &group = groups[indexes.value(w.key)];
            group.windows.append(TaskbarItem{w.window, use->active, w.window->isMinimized()});
            if (newer(w.window, group.mruWindow))
                group.mruWindow = w.window;
        } else if (newer(w.window, mruElsewhere.value(w.key))) {
            mruElsewhere.insert(w.key, w.window);
        }
    }

    groups.removeIf([](const TaskbarGroup &g) { return !g.pinned && !g.isRunning(); });
    if (m_showElsewhere) {
        for (TaskbarGroup &group : groups) {
            if (!group.isRunning() && mruElsewhere.contains(group.key)) {
                group.elsewhere = true;
                group.mruWindow = mruElsewhere.value(group.key);
            }
        }
    }
    const int moving = indexOf(groups, m_moveKey);
    if (moving >= 0)
        groups.move(moving, clampMove(groups, moving, m_moveTo));
    return groups;
}

void TaskbarView::applyGroups(const QList<TaskbarGroup> &next)
{
    if (m_groups == next)
        return;

    QHash<QString, TaskbarGroup> byKey;
    for (const TaskbarGroup &group : next)
        byKey.insert(group.key, group);

    // Contents first, so no slot sees a window that's already gone.
    QStringList changedKeys;
    for (TaskbarGroup &group : m_groups) {
        TaskbarGroup updated = byKey.value(group.key);
        updated.key = group.key;
        if (group == updated)
            continue;
        group = updated;
        changedKeys.append(group.key);
    }

    for (int i = m_groups.size() - 1; i >= 0; --i) {
        if (!byKey.contains(m_groups.at(i).key)) {
            m_groups.removeAt(i);
            emit groupRemoved(i);
        }
    }
    for (int i = 0; i < next.size(); ++i) {
        const int from = indexOf(m_groups, next.at(i).key);
        if (from < 0) {
            m_groups.insert(i, next.at(i));
            emit groupInserted(i);
        } else if (from != i) {
            m_groups.move(from, i);
            emit groupMoved(from, i);
        }
    }
    for (const QString &key : std::as_const(changedKeys)) {
        const int index = indexOf(m_groups, key);
        if (index >= 0)
            emit groupChanged(index);
    }
    emit updated();
}
