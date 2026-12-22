// SPDX-License-Identifier: LGPL-3.0-or-later

#include "contextmenu.h"
#include "forestbus.h"
#include "propertieswidget.h"
#include "menuanchor.h"
#include "panelconfig.h"
#include "../taskbar/taskbarconfig.h"

#include <QMenu>
#include <qt6xdg/XdgIcon>
#include <qt6xdg/XdgDirs>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include "fileops.h"

namespace {

bool hasTaskbar()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Panel"));
    const QList<panelconfig::PluginEntry> applets = panelconfig::readPlugins(settings);
    return std::any_of(applets.cbegin(), applets.cend(),
                       [](const panelconfig::PluginEntry &e) { return e.name == QLatin1String("taskbar"); });
}

} // namespace

contextmenu::contextmenu()
{
    cmenu = new QMenu;
    cmenu->addAction(XdgIcon::fromTheme("list-add"), "Add to quicklaunch", this, &contextmenu::add2Quicklaunch);
    pinAction = cmenu->addAction(QString(), this, &contextmenu::togglePin);
    cmenu->addAction(XdgIcon::fromTheme("user-desktop"), "Show on desktop", this, &contextmenu::showOnDesktop);
    //cmenu->addAction(XdgIcon::fromTheme("application-x-executable"), "Run as root", this, &contextmenu::runAsRoot);
    cmenu->addAction(XdgIcon::fromTheme("edit-entry"), "Properties", this, &contextmenu::showProperties);
}

contextmenu::~contextmenu()
{
    delete cmenu;
}

void contextmenu::show(XdgDesktopFile deskfile, const QString &pinId, QWidget *anchor, QPoint pos){
    currentDeskFile = deskfile;
    currentPinId = pinId;
    pinAction->setVisible(hasTaskbar());
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Taskbar"));
    const bool pinned = taskbarconfig::readPins(settings).contains(pinId);
    pinAction->setText(pinned ? "Unpin from taskbar" : "Pin to taskbar");
    pinAction->setIcon(XdgIcon::fromTheme(pinned ? "window-unpin" : "window-pin"));
    menuanchor::anchorMenuAtPoint(cmenu, anchor, pos);
    cmenu->popup(anchor->mapToGlobal(pos));
}

void contextmenu::add2Quicklaunch(){
    forestbus::callAsync(forestbus::quicklaunch, QStringLiteral("addlauncher"), {currentDeskFile.fileName()});
}

// The taskbar watches its config.
void contextmenu::togglePin(){
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Taskbar"));
    QStringList pins = taskbarconfig::readPins(settings);
    if (pins.removeAll(currentPinId) == 0)
        pins.append(currentPinId);
    taskbarconfig::writePins(settings, pins);
}

void contextmenu::showOnDesktop(){
    fileops::installLauncher(currentDeskFile.fileName(), XdgDirs::userDir(XdgDirs::Desktop));
}

void contextmenu::runAsRoot(){

}

void contextmenu::showProperties(){
    if (currentDeskFile.isValid()){
        propertieswidget *pwidget = new propertieswidget;
        pwidget->setAttribute(Qt::WA_DeleteOnClose);
        pwidget->setWindowFlags(Qt::Dialog);
        pwidget->setdata(currentDeskFile.name(),
                         currentDeskFile.localizedValue("Exec").toString(),
                         currentDeskFile.comment(),
                         currentDeskFile.iconName(),
                         currentDeskFile.fileName());
        pwidget->show();
    }
}
