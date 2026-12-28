// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARAPPLET_H
#define TASKBARAPPLET_H

#include "panelpluginterface.h"
#include "recentfiles.h"
#include "taskbarview.h"
#include "taskbarwindow.h"

#include <QList>
#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <QWidget>

class LauncherEntries;
class PanelSeparator;
class QBoxLayout;
class TaskbarButton;
class TaskbarModel;
class TaskbarPreview;
class WorkspaceTracker;

// One taskbar: a view of the shared model, with a button per window or idle pin,
// or one per app when grouped.
class TaskbarApplet : public QWidget, public PanelApplet
{
    Q_OBJECT

public:
    TaskbarApplet(TaskbarModel *model, TaskbarView::Filter isHere, const PanelAppletContext &context,
                  QWidget *parent = nullptr, LauncherEntries *entries = nullptr);

    QWidget *widget() override { return this; }
    void reloadSettings() override;
    void onPanelEdgeChanged(Qt::Edge edge, Qt::Orientation orientation) override;
    void onPanelScaleChanged(qreal scale) override;
    void populateContextMenu(QMenu *menu, QWidget *target) override;
    QWidget *contextMenuAnchor(QWidget *target) override;

    // As long as its buttons. They shrink to fit when the panel is full, so
    // the minimum is just enough to drop a pin on.
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void updateLayout();
    void syncButtons();
    TaskbarButton *createButton();
    void updateIcons();
    void click(TaskbarButton *button);
    void launch(TaskbarButton *button);
    void showWindowMenu(TaskbarButton *button);
    TaskbarButton *buttonFor(QWidget *target) const;
    // The app's [Desktop Action]s and recent files, owned by menu but not added yet.
    QList<QAction *> appActions(const QString &key, QMenu *menu);
    // Null if there are none.
    QMenu *recentMenu(const XdgDesktopFile &app, QMenu *menu);
    void addPinAction(QMenu *menu, const QString &key);

    // Activates the button's window once a drag has rested on it.
    void hoverDrag(TaskbarButton *button);

    void drag(TaskbarButton *button, const QPoint &pos);
    void endDrag(bool save);
    int along(const QPoint &pos) const;
    int &along(QSize &size) const;
    // Middle of the group's buttons, along the panel.
    int groupCenter(const QString &id) const;

    int scaledMaxButtonSize() const;
    int scaledMinimumLength() const;

    TaskbarModel *m_model;
    LauncherEntries *m_entries; // may be null
    WorkspaceTracker *m_workspaces = nullptr; // host-owned
    TaskbarView *m_view;
    Qt::Edge m_edge;
    TaskbarView::OpenPins m_openPins = TaskbarView::OpenPins::InPlace;
    TaskbarView::Elsewhere m_elsewhere = TaskbarView::Elsewhere::Hide;
    bool m_separatorSetting = false;
    bool m_groupedSetting = false;
    bool m_grouped = false; // the setting, or a vertical panel
    int m_maxButtonSize = 0;
    qreal m_scale = 1.0;
    QBoxLayout *m_layout;
    PanelSeparator *m_separator; // only in the layout while shown
    QList<TaskbarButton *> m_buttons; // in layout order
    TaskbarButton *m_dragged = nullptr;
    TaskbarPreview *m_preview;

    bool m_dragPins = false; // the drag over us is pinnable .desktop files
    QTimer m_raiseTimer;
    TaskbarButton *m_raiseButton = nullptr; // under the drag

    RecentFiles m_recent;
    QPointer<QMenu> m_recentMenu;
    QMenu m_menu;
    QMenu m_workspaceMenu;
    QPointer<TaskbarButton> m_menuButton;
    QList<TaskbarWindow *> m_menuWindows; // only to compare
};

#endif // TASKBARAPPLET_H
