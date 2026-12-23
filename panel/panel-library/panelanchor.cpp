// SPDX-License-Identifier: LGPL-3.0-or-later

#include "panelanchor.h"
#include "menuanchor.h"

#include <QApplication>
#include <QCursor>
#include <QMenu>
#include <QPointer>
#include <QTimer>
#include <QVariant>
#include <QWidget>

namespace {

constexpr char kPanelEdgeProperty[] = "_forest_panel_edge";

class MenuToggleGuard : public PressCloseGuard
{
public:
    explicit MenuToggleGuard(QMenu *menu) : PressCloseGuard(menu)
    {
        connect(menu, &QMenu::aboutToHide, this, [this]{ onHide(); });
    }

    QPointer<QWidget> launcher;
};

MenuToggleGuard *menuToggleGuard(QMenu *menu)
{
    for (QObject *child : menu->children())
        if (auto *guard = dynamic_cast<MenuToggleGuard*>(child))
            return guard;
    return nullptr;
}

} // namespace

PressCloseGuard::PressCloseGuard(QObject *parent) : QObject(parent) {}

PressCloseGuard::~PressCloseGuard()
{
    if (qApp)
        qApp->removeEventFilter(this);
}

void PressCloseGuard::onHide(Qt::MouseButtons buttons)
{
    if (QGuiApplication::mouseButtons() & buttons) {
        active = true;
        qApp->installEventFilter(this);
    }
}

bool PressCloseGuard::eventFilter(QObject *, QEvent *event)
{
    if (active && event->type() == QEvent::MouseButtonRelease) {
        qApp->removeEventFilter(this);
        QTimer::singleShot(0, this, [this]{ active = false; });
    }
    return false;
}

void setPanelEdge(QWidget *toplevel, Qt::Edge edge)
{
    if (toplevel)
        toplevel->setProperty(kPanelEdgeProperty, int(edge));
}

Qt::Edge panelEdge(const QWidget *widget)
{
    if (!widget)
        return Qt::BottomEdge;
    const QWidget *toplevel = widget->window();
    const QVariant prop = toplevel ? toplevel->property(kPanelEdgeProperty) : QVariant();
    if (!prop.isValid())
        return Qt::BottomEdge;
    switch (prop.toInt()) {
    case Qt::TopEdge:    return Qt::TopEdge;
    case Qt::BottomEdge: return Qt::BottomEdge;
    case Qt::LeftEdge:   return Qt::LeftEdge;
    case Qt::RightEdge:  return Qt::RightEdge;
    default:             return Qt::BottomEdge;
    }
}

bool isPanelWidget(const QWidget *widget)
{
    return widget->window()->property(kPanelEdgeProperty).isValid();
}

PanelAnchor panelAnchor(QWidget *launcher, PositionpPolicy policy)
{
    QWidget *toplevel = launcher->window();
    const Qt::Edge edge = panelEdge(launcher);
    const bool vertical = panelOrientation(edge) == Qt::Vertical;
    const bool onMouse = (policy == CenteredOnMouse || policy == EdgeAlignedOnMouse);
    const bool edgeAligned = (policy == EdgeAlignedOnWidget || policy == EdgeAlignedOnMouse);

    // Full toplevel thickness so the anchor edges are the panel's, not the launcher's.
    PanelAnchor result;
    if (vertical) {
        if (onMouse)
            result.rect = QRect(0, toplevel->mapFromGlobal(QCursor::pos()).y(), toplevel->width(), 1);
        else
            result.rect = QRect(0, launcher->mapTo(toplevel, QPoint(0, 0)).y(), toplevel->width(), launcher->height());

        result.anchor = (edge == Qt::LeftEdge) ? Qt::Edges(Qt::RightEdge) : Qt::Edges(Qt::LeftEdge);
        result.gravity = result.anchor;
        if (edgeAligned) {
            result.anchor |= Qt::TopEdge;
            result.gravity |= Qt::BottomEdge;
        }
    } else {
        if (onMouse)
            result.rect = QRect(toplevel->mapFromGlobal(QCursor::pos()).x(), 0, 1, toplevel->height());
        else
            result.rect = QRect(launcher->mapTo(toplevel, QPoint(0, 0)).x(), 0, launcher->width(), toplevel->height());

        result.anchor = (edge == Qt::TopEdge) ? Qt::Edges(Qt::BottomEdge) : Qt::Edges(Qt::TopEdge);
        result.gravity = result.anchor;
        if (edgeAligned) {
            result.anchor |= Qt::LeftEdge;
            result.gravity |= Qt::RightEdge;
        }
    }
    return result;
}

void anchorMenuOnLauncher(QMenu *menu, QWidget *launcher, PositionpPolicy policy)
{
    const PanelAnchor a = panelAnchor(launcher, policy);
    menuanchor::anchorMenu(menu, launcher->window(), a.rect, a.anchor, a.gravity,
                           menuanchor::SlideX | menuanchor::SlideY);
}

bool menuClosedByLauncherClick(QMenu *menu, QWidget *launcher)
{
    const MenuToggleGuard *guard = menuToggleGuard(menu);
    return guard && guard->isActive() && guard->launcher == launcher;
}

void popupMenuOnLauncher(QMenu *menu, QWidget *launcher, PositionpPolicy policy)
{
    if (menuClosedByLauncherClick(menu, launcher))
        return;
    MenuToggleGuard *guard = menuToggleGuard(menu);
    if (!guard)
        guard = new MenuToggleGuard(menu);
    guard->launcher = launcher;
    anchorMenuOnLauncher(menu, launcher, policy);
    menu->popup(launcher->mapToGlobal(QPoint(0, 0)));
}
