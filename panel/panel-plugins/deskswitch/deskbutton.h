// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef DESKBUTTON_H
#define DESKBUTTON_H

#include <QFrame>
#include <QMouseEvent>

class deskbutton : public QFrame
{
    Q_OBJECT

public:
    deskbutton(int desknumber);

signals:
    void clicked(int num);

public slots:
    void setactive(int num);
    int desknumber(){return desknum;}
    void setNumDeskWindows(int num);
    void setScale(qreal scale);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void layoutWindows();

    int desknum = 0;
    int numDeskWindows = 0;
    qreal m_scale = 1.0;
    QList<QFrame*> windows;
};

#endif // DESKBUTTON_H
