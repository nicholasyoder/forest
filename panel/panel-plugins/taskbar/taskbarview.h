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
    QString id;  // unique in the view; the key unless pins are separate
    QString key; // see TaskbarModel
    bool pinned = false;
    bool atPins = false;        // among the pins, rather than the open apps after them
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

    // See taskbarconfig::openpins.
    enum class OpenPins { InPlace, Slide, Separate };
    // See taskbarconfig::elsewhere.
    enum class Elsewhere { Hide, OnPins, Show };

    // isHere: whether a window belongs on this panel. Call refresh() when its
    // answers change.
    TaskbarView(TaskbarModel *model, Filter isHere, QObject *parent = nullptr);

    const QList<TaskbarGroup> &groups() const { return m_groups; }

    // byWindow: separate from the pins, every window is a group of its own.
    void setOpenPins(OpenPins mode, bool byWindow);

    void setElsewhere(Elsewhere mode);

    // For drags: shows a group at `to`, clamped to its own section (pins or open
    // apps), in this view only. finishMove() saves that to the model or undoes it.
    void previewMove(const QString &id, int to);
    void finishMove(bool save);

public slots:
    void refresh();

signals:
    // Emitted one step at a time, with groups() matching each step.
    void groupInserted(int index);
    void groupRemoved(int index);
    void groupMoved(int from, int to);
    // Anything in the group but its id. Titles aren't tracked here.
    void groupChanged(int index);
    // Once after all of the above, with the final groups().
    void updated();

private:
    QList<TaskbarGroup> buildGroups() const;
    void applyGroups(const QList<TaskbarGroup> &next);

    TaskbarModel *m_model;
    Filter m_isHere;
    OpenPins m_openPins = OpenPins::InPlace;
    bool m_byWindow = false;
    Elsewhere m_elsewhere = Elsewhere::Hide;
    QString m_moveId; // empty unless a move is being previewed
    int m_moveTo = 0;
    QList<TaskbarGroup> m_groups;
    bool m_refreshing = false;
    bool m_refreshAgain = false;
};

#endif // TASKBARVIEW_H
