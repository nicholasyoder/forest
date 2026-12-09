// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MENUITEM_H
#define MENUITEM_H

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QUuid>
#include <QStyleOptionButton>

#include <qt6xdg/XdgDesktopFile>
#include <qt6xdg/XdgIcon>

#include "globals.h"

class menuitem : public QFrame
{
    Q_OBJECT
    Q_PROPERTY(QSize iconSize READ iconSize WRITE setIconSize)

public:
    menuitem(QUuid id, QIcon icon, QString text);

    QSize iconSize() const { return itemIconSize; }
    void setIconSize(const QSize &size) {
        if (size == itemIconSize) return;
        itemIconSize = size;
        updateGeometry();
        update();
    }
    QSize sizeHint() const override;

signals:
    void activated(QUuid id, ITEM_EVENT eventtype, QEvent *event);
    void focused(menuitem *item);

public slots:
    void setState(ITEM_STATE state);
    void setSelected(bool selected = true){itemSelected = selected; update();}
    QUuid uuid(){return itemID;}
    void resetAfterDrag(){allowDrag = false; currentState = NORMAL; update();}

protected:
    void paintEvent(QPaintEvent *) override;
    void changeEvent(QEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;

private:
    ITEM_STATE currentState = NORMAL;
    QUuid itemID;
    QIcon itemIcon;
    QString itemText;
    QSize itemIconSize{16, 16};
    bool itemSelected = false;
    bool allowDrag = false;
    QPoint dragStartPos;
};

#endif // MENUITEM_H
