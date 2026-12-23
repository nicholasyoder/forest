// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELANCHOR_H
#define PANELANCHOR_H

#include <QObject>
#include <QRect>

class QMenu;
class QWidget;

// Flags a hide caused by a mouse press until its matching release is delivered,
// so a click on the launcher toggles a popup or menu instead of reopening it.
class PressCloseGuard : public QObject
{
    Q_OBJECT
public:
    explicit PressCloseGuard(QObject *parent = nullptr);
    ~PressCloseGuard() override;

    void onHide(Qt::MouseButtons buttons = Qt::AllButtons);
    bool isActive() const { return active; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool active = false;
};

enum PositionpPolicy { CenteredOnWidget, EdgeAlignedOnWidget, CenteredOnMouse, EdgeAlignedOnMouse };

// Per-panel edge stored on the panel's layer-shell toplevel window so popups
// and applets never need to read a single global Panel.conf position key.
void setPanelEdge(QWidget *toplevel, Qt::Edge edge);
Qt::Edge panelEdge(const QWidget *widget);
// On a panel itself, rather than in one of its popups.
bool isPanelWidget(const QWidget *widget);
inline Qt::Orientation panelOrientation(Qt::Edge edge)
{
    return (edge == Qt::LeftEdge || edge == Qt::RightEdge) ? Qt::Vertical : Qt::Horizontal;
}

// xdg_positioner anchor for a popup off a panel launcher; rect is in launcher->window() coords.
struct PanelAnchor {
    QRect rect;
    Qt::Edges anchor;
    Qt::Edges gravity;
};

PanelAnchor panelAnchor(QWidget *launcher, PositionpPolicy policy);

// Call before every popup()/exec() of a menu opened from a panel launcher.
void anchorMenuOnLauncher(QMenu *menu, QWidget *launcher, PositionpPolicy policy);

// Anchors and pops up menu, unless this click on launcher is the one that just closed it.
void popupMenuOnLauncher(QMenu *menu, QWidget *launcher, PositionpPolicy policy);

// True while delivering the release whose press closed menu, if menu was last opened from launcher.
// For async openers (the tray) that must check before popupMenuOnLauncher runs.
bool menuClosedByLauncherClick(QMenu *menu, QWidget *launcher);

#endif // PANELANCHOR_H
