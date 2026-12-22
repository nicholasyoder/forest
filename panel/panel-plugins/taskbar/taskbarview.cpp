// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbarview.h"

#include "taskbarmodel.h"
#include "taskbarwindow.h"

#include <QHash>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <utility>

namespace {

int indexOf(const QList<TaskbarGroup> &groups, const QString &id)
{
    const auto it = std::find_if(groups.cbegin(), groups.cend(),
                                 [&id](const TaskbarGroup &g) { return g.id == id; });
    return it == groups.cend() ? -1 : int(it - groups.cbegin());
}

// Keeps a move within the group's own section.
int clampMove(const QList<TaskbarGroup> &groups, int from, int to)
{
    const int pins = std::count_if(groups.cbegin(), groups.cend(), [](const TaskbarGroup &g) { return g.atPins; });
    return groups.at(from).atPins ? qBound(0, to, pins - 1) : qBound(pins, to, int(groups.size()) - 1);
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
    return id == other.id && key == other.key && pinned == other.pinned && atPins == other.atPins
        && elsewhere == other.elsewhere && windows == other.windows
        && mruWindow == other.mruWindow;
}

TaskbarView::TaskbarView(TaskbarModel *model, Filter isHere, QObject *parent)
    : QObject(parent), m_model(model), m_isHere(std::move(isHere))
{
    connect(m_model, &TaskbarModel::changed, this, &TaskbarView::refresh);
    refresh();
}

void TaskbarView::setOpenPins(OpenPins mode, bool byWindow)
{
    m_openPins = mode;
    m_byWindow = byWindow;
    refresh();
}

void TaskbarView::setElsewhere(Elsewhere mode)
{
    m_elsewhere = mode;
    refresh();
}

void TaskbarView::previewMove(const QString &id, int to)
{
    if (id == m_moveId && to == m_moveTo)
        return;
    m_moveId = id;
    m_moveTo = to;
    refresh();
}

void TaskbarView::finishMove(bool save)
{
    const QString id = std::exchange(m_moveId, {});
    if (save) {
        const QList<TaskbarGroup> unmoved = buildGroups();
        const int from = indexOf(unmoved, id);
        if (from >= 0) {
            const TaskbarGroup &group = unmoved.at(from);
            const TaskbarGroup &target = unmoved.at(clampMove(unmoved, from, m_moveTo));
            if (group.atPins)
                m_model->moveApp(group.key, target.key);
            else if (m_openPins == OpenPins::Separate && m_byWindow)
                m_model->moveWindow(group.mruWindow, target.mruWindow);
            else
                m_model->moveOpenApp(group.key, target.key);
        }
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
    QHash<TaskbarWindow *, bool> here; // every window in the model
    for (const TaskbarModel::Window &w : m_model->windows())
        here.insert(w.window, m_elsewhere == Elsewhere::Show || m_isHere(w.window));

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
    const bool separate = m_openPins == OpenPins::Separate;
    const auto makeGroup = [&](const QString &key, bool atPins) {
        TaskbarGroup group;
        group.id = separate && !atPins ? QStringLiteral("open:") + key : key;
        group.key = key;
        group.pinned = m_model->isPinned(key);
        group.atPins = atPins;
        return group;
    };
    QHash<QString, TaskbarGroup> open; // apps with windows here
    QList<TaskbarGroup> single;        // the same windows, one by one
    QHash<QString, TaskbarWindow *> mruElsewhere;
    for (const TaskbarModel::Window &w : m_model->windows()) {
        const auto use = owners.constFind(w.window);
        if (use == owners.cend())
            continue;
        if (here.value(w.window)) {
            const TaskbarItem item{w.window, use->active, w.window->isMinimized()};
            single.append(makeGroup(w.key, false));
            single.last().id = QStringLiteral("window:%1").arg(quintptr(w.window), 0, 16);
            single.last().windows = {item};
            single.last().mruWindow = w.window;
            if (!open.contains(w.key))
                open.insert(w.key, makeGroup(w.key, false));
            TaskbarGroup &group = open[w.key];
            group.windows.append(item);
            if (newer(w.window, group.mruWindow))
                group.mruWindow = w.window;
        } else if (newer(w.window, mruElsewhere.value(w.key))) {
            mruElsewhere.insert(w.key, w.window);
        }
    }

    QList<TaskbarGroup> groups;
    for (const QString &key : m_model->appKeys()) {
        if (!m_model->isPinned(key))
            continue;
        TaskbarGroup pin = makeGroup(key, true);
        if (!separate && open.contains(key)) {
            if (m_openPins == OpenPins::Slide)
                continue; // it's with the open apps
            pin = open.take(key);
            pin.atPins = true;
        } else if (!separate && m_elsewhere == Elsewhere::OnPins && mruElsewhere.contains(key)) {
            pin.elsewhere = true;
            pin.mruWindow = mruElsewhere.value(key);
        }
        groups.append(pin);
    }
    if (separate && m_byWindow) {
        groups.append(single);
    } else {
        for (const QString &key : m_model->openKeys()) {
            if (open.contains(key))
                groups.append(open.value(key));
        }
    }
    const int moving = indexOf(groups, m_moveId);
    if (moving >= 0)
        groups.move(moving, clampMove(groups, moving, m_moveTo));
    return groups;
}

void TaskbarView::applyGroups(const QList<TaskbarGroup> &next)
{
    if (m_groups == next)
        return;

    QHash<QString, TaskbarGroup> byId;
    for (const TaskbarGroup &group : next)
        byId.insert(group.id, group);

    // Contents first, so no slot sees a window that's already gone.
    QStringList changedIds;
    for (TaskbarGroup &group : m_groups) {
        TaskbarGroup gone;
        gone.id = group.id;
        gone.key = group.key;
        const TaskbarGroup updated = byId.value(group.id, gone);
        if (group == updated)
            continue;
        group = updated;
        changedIds.append(group.id);
    }

    for (int i = m_groups.size() - 1; i >= 0; --i) {
        if (!byId.contains(m_groups.at(i).id)) {
            m_groups.removeAt(i);
            emit groupRemoved(i);
        }
    }
    for (int i = 0; i < next.size(); ++i) {
        const int from = indexOf(m_groups, next.at(i).id);
        if (from < 0) {
            m_groups.insert(i, next.at(i));
            emit groupInserted(i);
        } else if (from != i) {
            m_groups.move(from, i);
            emit groupMoved(from, i);
        }
    }
    for (const QString &id : std::as_const(changedIds)) {
        const int index = indexOf(m_groups, id);
        if (index >= 0)
            emit groupChanged(index);
    }
    emit updated();
}
