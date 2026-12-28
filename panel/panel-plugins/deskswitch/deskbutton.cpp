// SPDX-License-Identifier: LGPL-3.0-or-later

#include "deskbutton.h"

#include <QStyle>
#include <cmath>

deskbutton::deskbutton(int desknumber)
{
    desknum = desknumber;
    setObjectName("panelDeskButton");
    setProperty("active", false);

    for (int i = 0; i < 3; i++){
        QFrame *window = new QFrame(this);
        window->setObjectName("panelDeskWindow");
        window->setAttribute(Qt::WA_TransparentForMouseEvents);
        window->hide();
        windows << window;
    }
}

void deskbutton::setactive(int num)
{
    const bool active = num == desknum;
    if (property("active").toBool() == active)
        return;

    setProperty("active", active);
    // QSS matches dynamic properties only at polish time; children use them via descendant selectors.
    style()->unpolish(this);
    style()->polish(this);
    for (QFrame *window : std::as_const(windows)){
        style()->unpolish(window);
        style()->polish(window);
    }
}

void deskbutton::setNumDeskWindows(int num)
{
    numDeskWindows = num;
    layoutWindows();
}

void deskbutton::setScale(qreal scale)
{
    if (qFuzzyCompare(m_scale, scale))
        return;
    m_scale = scale;
    layoutWindows();
}

void deskbutton::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    layoutWindows();
}

void deskbutton::layoutWindows()
{
    static const QList<int> offsets[] = {{}, {0}, {-1, 1}, {-2, 0, 2}};
    const QList<int> &shown = offsets[qBound(0, numDeskWindows, 3)];

    const QRect area = contentsRect();
    const int size = qMin(area.width(), area.height()) / 2;
    QRect box(0, 0, size, size);
    box.moveCenter(area.center());

    for (int i = 0; i < windows.length(); i++){
        if (i < shown.length()){
            int delta = int(std::lround(shown[i] * m_scale));
            if (shown[i] != 0 && delta == 0)
                delta = shown[i] > 0 ? 1 : -1;
            windows[i]->setGeometry(box.translated(delta, delta));
            windows[i]->show();
        }
        else
            windows[i]->hide();
    }
}

void deskbutton::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        emit clicked(desknum);

    event->ignore();
}
