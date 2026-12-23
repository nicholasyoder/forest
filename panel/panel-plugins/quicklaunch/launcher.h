// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef LAUNCHER_H
#define LAUNCHER_H

#include <QFile>
#include <QMouseEvent>
#include <QDir>
#include <QSettings>

#include "panelbutton.h"

class launcher : public panelbutton {
    Q_OBJECT

public:
    launcher(int num, QString desktopfilepath);

    void updateIcon();

    int lnum = 0;
    QString dfilepath;

signals:
    void moved(launcher *l, bool up);
    void movefinished();

public slots:
    void runcommand();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event);
    void mouseMoveEvent(QMouseEvent *event);
    void mousePressEvent(QMouseEvent *){setDown(true);}

private:
    bool dragged = false;

};

#endif // LAUNCHER_H
