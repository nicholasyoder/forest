// SPDX-License-Identifier: LGPL-3.0-or-later

#include "geometrymanager.h"

#include <QApplication>
#include <QEvent>
#include <QScreen>
#include <QStyle>
#include <QVBoxLayout>
#include <QWindow>
#include <LayerShellQt/Window>

#include "panelanchor.h"
#include "screentracker.h"

GeometryManager::GeometryManager(QWidget *panel) : panel_widget(panel) {
    build_shell();

    ScreenTracker *tracker = new ScreenTracker(this);
    // Only rebuild if the panel's screen changed: a rebuild remaps the panel, which briefly doubles its exclusive zone.
    connect(tracker, &ScreenTracker::screens_replaced, this, &GeometryManager::handle_geometry_change);
    connect(tracker, &ScreenTracker::geometry_changed, this, &GeometryManager::handle_geometry_change);
    connect(tracker, &ScreenTracker::primary_changed, this, &GeometryManager::handle_geometry_change);
}

// panel_widget is never the top-level itself: LayerShellQt only attaches the
// layer-shell role once per QWindow, so moving outputs needs a fresh shell.
void GeometryManager::build_shell() {
    shell = new QWidget();
    shell->setAttribute(Qt::WA_TranslucentBackground);
    shell->setWindowFlags(Qt::FramelessWindowHint);
    setPanelEdge(shell, panel_edge);
    shell->installEventFilter(this);

    auto *layout = new QVBoxLayout(shell);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(panel_widget);
    panel_widget->show();

    shell->winId(); // force native window creation so windowHandle() is valid
    shell_screen = ScreenTracker::primary();
    if (shell_screen)
        shell->windowHandle()->setScreen(shell_screen);
    layer_window = LayerShellQt::Window::get(shell->windowHandle());
    layer_window->setLayer(LayerShellQt::Window::LayerTop);
    layer_window->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityOnDemand);
    layer_window->setScope("forest-panel");
}

void GeometryManager::rebuild_shell() {
    QWidget *old_shell = shell;
    build_shell(); // reparents panel_widget out of old_shell
    update_geometry();
    old_shell->deleteLater();
}

void GeometryManager::handle_geometry_change() {
    if (ScreenTracker::primary() != shell_screen)
        rebuild_shell();
    else
        update_geometry();
}

GeometryManager::~GeometryManager(){
    panel_widget->setParent(nullptr); // the panel owns us, not the other way round
    delete shell;
}

void GeometryManager::set_fixed_size(int size){
    fixed_panel_size = size;
}

void GeometryManager::set_panel_edge(Qt::Edge edge){
    panel_edge = edge;
    setPanelEdge(shell, panel_edge);
}

void GeometryManager::set_reserve_screen_space(bool reserve){
    reserve_screen_space = reserve;
}

// Also shows the shell (panel_widget's show() only affects the child).
void GeometryManager::update_geometry(){
    setPanelEdge(shell, panel_edge);

    // reset fixed size
    shell->setMinimumSize(0,0);
    shell->setMaximumSize(QWIDGETSIZE_MAX,QWIDGETSIZE_MAX);

    const bool vertical = panelOrientation(panel_edge) == Qt::Vertical;

    // default to sizeHint when no fixed size is set
    if(fixed_panel_size == 0)
        fixed_panel_size = vertical ? panel_widget->sizeHint().width() : panel_widget->sizeHint().height();

    fixed_panel_size = qMax(1, fixed_panel_size); // an empty panel's can be 0, a protocol error

    // Long axis comes from the compositor (anchored on both ends); setting it
    // here fights its configure in a resize loop.
    if (vertical) {
        shell->setFixedWidth(fixed_panel_size);
        const LayerShellQt::Window::Anchor edgeAnchor =
            (panel_edge == Qt::LeftEdge) ? LayerShellQt::Window::AnchorLeft : LayerShellQt::Window::AnchorRight;
        layer_window->setAnchors(LayerShellQt::Window::Anchors(edgeAnchor | LayerShellQt::Window::AnchorTop | LayerShellQt::Window::AnchorBottom));
    } else {
        shell->setFixedHeight(fixed_panel_size);
        const LayerShellQt::Window::Anchor edgeAnchor =
            (panel_edge == Qt::TopEdge) ? LayerShellQt::Window::AnchorTop : LayerShellQt::Window::AnchorBottom;
        layer_window->setAnchors(LayerShellQt::Window::Anchors(edgeAnchor | LayerShellQt::Window::AnchorLeft | LayerShellQt::Window::AnchorRight));
    }

    layer_window->setExclusiveZone(reserve_screen_space ? fixed_panel_size : 0);
    shell->show();
    apply_collapsed();
    shell->update(); // LayerShellQt's changes only apply with the next commit
}

void GeometryManager::set_collapsed(bool c){
    if (collapsed == c)
        return;
    collapsed = c;
    apply_collapsed();
}

void GeometryManager::set_extent(int length, Qt::Alignment alignment){
    extent = length;
    extent_alignment = alignment;
    update_input_region();
}

bool GeometryManager::eventFilter(QObject *object, QEvent *event){
    if (object == shell && event->type() == QEvent::Resize)
        update_input_region();
    return QObject::eventFilter(object, event);
}

// Collapsed keeps the surface mapped (no remap focus-steal, popups stay anchored).
void GeometryManager::apply_collapsed(){
    panel_widget->setVisible(!collapsed);
    update_input_region();
}

// Collapsed leaves a 1px hover strip along the whole edge, however long the panel is.
void GeometryManager::update_input_region(){
    const bool vertical = panelOrientation(panel_edge) == Qt::Vertical;
    QRect rect = shell->rect();
    if (extent > 0 && !collapsed) {
        const QSize size = vertical ? QSize(rect.width(), extent) : QSize(extent, rect.height());
        rect = QStyle::alignedRect(panel_widget->layoutDirection(), extent_alignment, size.boundedTo(rect.size()), rect);
    }
    if (collapsed) {
        switch (panel_edge) {
        case Qt::LeftEdge:   rect.setWidth(1); break;
        case Qt::RightEdge:  rect.setLeft(rect.right()); break;
        case Qt::TopEdge:    rect.setHeight(1); break;
        case Qt::BottomEdge: rect.setTop(rect.bottom()); break;
        }
    }
    // Not QWidget::setMask(), which would clip painting too.
    QWindow *window = shell->windowHandle();
    const QRegion region = extent > 0 || collapsed ? QRegion(rect) : QRegion();
    if (window->mask() == region)
        return;
    window->setMask(region);
    shell->update(); // applies with the next commit
}
