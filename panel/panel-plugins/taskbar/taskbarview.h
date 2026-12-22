// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARVIEW_H
#define TASKBARVIEW_H

#include <QList>
#include <QObject>
#include <QString>

#include <functional>

class TaskbarModel;
class TaskbarWindow;

// A window with its own button. Its dialogs count towards active.
struct TaskbarItem
{
    TaskbarWindow *window = nullptr;
    bool active = false;
    bool minimized = false;

    bool operator==(const TaskbarItem &other) const;
};

struct TaskbarGroup
{
    QString key; // see TaskbarModel
    bool pinned = false;
    bool elsewhere = false;     // all its windows are on other workspaces
    QList<TaskbarItem> windows; // the ones here, in the order they opened
    // Most recently used of windows, or of those elsewhere if that's set.
    TaskbarWindow *mruWindow = nullptr;

    bool isRunning() const { return !windows.isEmpty(); }
    bool isActive() const;
    bool isMinimized() const; // all of them
    bool operator==(const TaskbarGroup &other) const;
};

// One panel's filtered view of the shared model.
class TaskbarView : public QObject
{
    Q_OBJECT

public:
    using Filter = std::function<bool(TaskbarWindow *)>;

    // isHere: whether a window belongs on this panel. Call refresh() when its
    // answers change.
    TaskbarView(TaskbarModel *model, Filter isHere, QObject *parent = nullptr);

    const QList<TaskbarGroup> &groups() const { return m_groups; }

    // See taskbarconfig::showelsewhere.
    void setShowElsewhere(bool show);

    // `to` is clamped to the group's own pinned or unpinned section.
    void moveGroup(int from, int to);

public slots:
    void refresh();

signals:
    // Emitted one step at a time, with groups() matching each step.
    void groupInserted(int index);
    void groupRemoved(int index);
    void groupMoved(int from, int to);
    // Anything in the group but its key. Titles aren't tracked here.
    void groupChanged(int index);
    // Once after all of the above, with the final groups().
    void updated();

private:
    QList<TaskbarGroup> buildGroups() const;
    void applyGroups(const QList<TaskbarGroup> &next);
    int indexOf(const QString &key) const;

    TaskbarModel *m_model;
    Filter m_isHere;
    bool m_showElsewhere = false;
    QList<TaskbarGroup> m_groups;
    bool m_refreshing = false;
    bool m_refreshAgain = false;
};

#endif // TASKBARVIEW_H
