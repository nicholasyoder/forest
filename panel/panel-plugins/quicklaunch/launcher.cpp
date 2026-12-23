// SPDX-License-Identifier: LGPL-3.0-or-later

#include "launcher.h"
#include <qt6xdg/XdgDesktopFile>

#include "panelanchor.h"
#include "xdgactivation.h"

launcher::launcher(int num, QString desktopfilepath) : panelbutton(Icon) {
    lnum = num;
    dfilepath = std::move(desktopfilepath);

    updateIcon();
    connect(this, &launcher::leftclicked, this, &launcher::runcommand);
}

void launcher::updateIcon(){
    XdgDesktopFile deskfile;
    deskfile.load(dfilepath);
    setIcon(deskfile.icon(QIcon::fromTheme("application-x-executable")));
    setToolTip(deskfile.name());
}

void launcher::runcommand(){
    // reload the deskfile instead of preserving the one loaded in the constructor
    // so if the desktop file is changed mid run, this uses the new file.
    XdgDesktopFile deskfile;
    deskfile.load(dfilepath);
    XdgActivation::instance()->request(this);
    XdgActivation::instance()->launch([deskfile](){ deskfile.startDetached(QStringList()); });
}

void launcher::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    paintButton(&painter, QIcon());
    paintPanelIcon(&painter, icon(), iconSize(), contentsRect());
}

void launcher::mouseReleaseEvent(QMouseEvent *event){
    setDown(false);

    if (dragged){
        dragged = false;
        emit movefinished();
    }
    else if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
        emit leftclicked();
    else if (event->button() == Qt::RightButton && rect().contains(event->position().toPoint()))
        event->ignore();

    emit mouseReleased(event);
}

void launcher::mouseMoveEvent(QMouseEvent *event){
    if (isDown()){
        const bool vertical = panelOrientation(panelEdge(this)) == Qt::Vertical;
        const qreal pos = vertical ? event->position().y() : event->position().x();
        if (pos < -5){
            dragged = true;
            emit moved(this, true);
        }
        else if (pos > (vertical ? height() : width()) + 5){
            dragged = true;
            emit moved(this, false);
        }
    }
}
