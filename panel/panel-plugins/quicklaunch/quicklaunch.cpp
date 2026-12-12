// SPDX-License-Identifier: LGPL-3.0-or-later

#include "quicklaunch.h"
#include "quicklaunchconfig.h"
#include "forestbus.h"
#include "xdgactivation.h"

quicklaunch::quicklaunch(QWidget *parent) : QWidget(parent){}
quicklaunch::~quicklaunch(){
    QDBusConnection::sessionBus().unregisterObject(QLatin1String(forestbus::quicklaunch.path));
    delete pmenu;
}

void quicklaunch::setupPlug(QBoxLayout *layout, QList<QAction*> itemlist){
    XdgActivation::instance(); // binds asynchronously; must be ready by the first launch
    basehlayout->setContentsMargins(QMargins(0,0,0,0));
    basehlayout->setSpacing(0);
    this->setLayout(basehlayout);
    this->setAcceptDrops(true);

    pmenu = new QMenu;
    pmenu->addActions(itemlist);

    pmenu->addSeparator();
    pmenu->addAction(QIcon::fromTheme("remove"), "Remove Launcher", this, &quicklaunch::removelauncher);

    parentlayout = layout;

    settings = new QSettings("Forest","Quicklaunch");

    layout->addWidget(this);
    basehlayout->setDirection(layout->direction());

    loadlaunchers();

    if (!QDBusConnection::sessionBus().registerObject(QLatin1String(forestbus::quicklaunch.path), this, QDBusConnection::ExportScriptableSlots))
        qCritical() << "Failed to register" << forestbus::quicklaunch.path << "on DBus:" << QDBusConnection::sessionBus().lastError().message();
}

void quicklaunch::dragEnterEvent(QDragEnterEvent *event){
    if (event->mimeData()->hasUrls()){
        bool hasurl = true;

        foreach (QUrl url, event->mimeData()->urls()){
            if (!url.isLocalFile() || !url.toLocalFile().endsWith(".desktop"))
                hasurl = false;
        }
        if (hasurl)
            event->acceptProposedAction();
    }
}

void quicklaunch::dropEvent(QDropEvent *event){
    if (event->mimeData()->hasUrls()){
        settings->sync();
        QStringList paths = quicklaunchconfig::readLaunchers(*settings);
        for (const QUrl &url : event->mimeData()->urls()){
            if (url.isLocalFile())
                paths.append(url.toLocalFile());
        }
        quicklaunchconfig::writeLaunchers(*settings, paths);
        settings->sync();

        event->acceptProposedAction();
        reloadlaunchers();
    }
}


void quicklaunch::reloadlaunchers(){
    launcherlist.clear();

    QLayoutItem *child;
    while ((child = basehlayout->takeAt(0)) != nullptr){
        delete child->widget();
        delete child;
    }
    loadlaunchers();
}

void quicklaunch::addlauncher(QString desktopfilepath){
    settings->sync();
    QStringList paths = quicklaunchconfig::readLaunchers(*settings);
    paths.append(desktopfilepath);
    quicklaunchconfig::writeLaunchers(*settings, paths);
    settings->sync();
    reloadlaunchers();
}

void quicklaunch::movelauncher(launcher *l, bool up){
    int index = basehlayout->indexOf(l);
    int listindex = launcherlist.indexOf(l);

    if (up){
        if (index != 0){
            QLayoutItem *item = basehlayout->takeAt(index);
            basehlayout->insertWidget(index-1, item->widget());
            launcherlist.move(listindex, listindex-1);
        }
    }
    else{
        if (index != basehlayout->count() - 1){
            QLayoutItem *item = basehlayout->takeAt(index);
            basehlayout->insertWidget(index+1, item->widget());
            launcherlist.move(listindex, listindex+1);
        }
    }
}

void quicklaunch::savelaunchermove(){
    QStringList paths;
    paths.reserve(launcherlist.count());
    for (int c = 0; c < launcherlist.count(); c++){
        launcherlist.at(c)->lnum = c;
        paths.append(launcherlist.at(c)->dfilepath);
    }
    quicklaunchconfig::writeLaunchers(*settings, paths);
    settings->sync();
}

void quicklaunch::loadlaunchers(){
    settings->sync();
    int c = 0;
    for (const QString &path : quicklaunchconfig::readLaunchers(*settings)){
        launcher *launch = new launcher(c, path);
        connect(launch, &launcher::moved, this, &quicklaunch::movelauncher);
        connect(launch, &launcher::movefinished, this, &quicklaunch::savelaunchermove);
        connect(launch, &launcher::rightclicked, this, &quicklaunch::showpopupmenu);
        basehlayout->addWidget(launch);
        launcherlist.append(launch);
        c++;
    }
}

void quicklaunch::showpopupmenu(int launchernum){
    currentlauncher = launchernum;
    popupMenuOnLauncher(pmenu, launcherlist.at(currentlauncher), EdgeAlignedOnWidget);
}

void quicklaunch::removelauncher(){
    launcher *l = launcherlist.at(currentlauncher);
    l->close();
    launcherlist.removeAt(currentlauncher);
    delete l;

    savelaunchermove();
}
