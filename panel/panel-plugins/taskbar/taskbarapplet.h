// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARAPPLET_H
#define TASKBARAPPLET_H

#include "panelpluginterface.h"
#include "taskbarview.h"
#include "taskbarwindow.h"

#include <QList>
#include <QMenu>
#include <QPointer>
#include <QWidget>

class QBoxLayout;
class TaskbarButton;
class TaskbarModel;
class WorkspaceTracker;

// One taskbar: a view of the shared model and a button per window or idle pin.
class TaskbarApplet : public QWidget, public PanelApplet
{
    Q_OBJECT

public:
    TaskbarApplet(TaskbarModel *model, TaskbarView::Filter isHere, const PanelAppletContext &context,
                  QWidget *parent = nullptr);

    QWidget *widget() override { return this; }
    void reloadSettings() override;
    void onPanelEdgeChanged(Qt::Edge edge, Qt::Orientation orientation) override;
    QWidget *contextMenuAnchor(QWidget *target) override;

    // No length of its own: it takes the panel's spare room and the buttons
    // shrink to fit, so it can't squeeze other applets or widen the panel.
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

private:
    void syncButtons();
    TaskbarButton *createButton();
    void updateIcons();
    void click(TaskbarButton *button);
    void launch(TaskbarButton *button);
    void showWindowMenu(TaskbarButton *button);

    TaskbarModel *m_model;
    WorkspaceTracker *m_workspaces = nullptr; // host-owned
    TaskbarView *m_view;
    Qt::Edge m_edge;
    int m_maxButtonSize = 0;
    QBoxLayout *m_layout;
    QList<TaskbarButton *> m_buttons; // in layout order

    QMenu m_menu;
    QMenu m_workspaceMenu;
    QPointer<TaskbarButton> m_menuButton;
    QPointer<TaskbarWindow> m_menuWindow;
};

#endif // TASKBARAPPLET_H
