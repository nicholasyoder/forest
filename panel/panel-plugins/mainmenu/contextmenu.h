// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CONTEXTMENU_H
#define CONTEXTMENU_H

#include <QObject>
#include <QPoint>
#include <qt6xdg/XdgDesktopFile>

class QAction;
class QMenu;
class QWidget;

class contextmenu : public QObject
{
    Q_OBJECT

public:
    contextmenu();
    ~contextmenu();

public slots:
    // pos is in anchor's coordinates. pinId: what the taskbar would pin, see
    // taskbarconfig::readPins().
    void show(XdgDesktopFile deskfile, const QString &pinId, QWidget *anchor, QPoint pos);

private slots:
    void add2Quicklaunch();
    void togglePin();
    void showOnDesktop();
    void runAsRoot();
    void showProperties();

private:
    XdgDesktopFile currentDeskFile;
    QString currentPinId;
    QMenu *cmenu = nullptr;
    QAction *pinAction = nullptr;
};

#endif // CONTEXTMENU_H
