// SPDX-License-Identifier: LGPL-3.0-or-later

#include "mainmenu.h"
#include "forestbus.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QTimer>
#include <QDir>

#include <qt6xdg/XdgDirs>

mainmenu::mainmenu() : panelbutton(Icon) {

}

mainmenu::~mainmenu(){
    QDBusConnection::sessionBus().unregisterObject(QLatin1String(forestbus::mainmenu.path));
    // appLdr first: its watcher would otherwise keep rescanning into a dead menu.
    delete appLdr;
    delete itemHandler;
    delete pBox;
    delete pMenu;
    delete cMenu;
}

void mainmenu::setupPlug(QBoxLayout *layout, QList<QAction*> itemlist){
    layout->addWidget(this);

    itemHandler = new itemhandler();
    connect(itemHandler, &itemhandler::categorySelect, this, &mainmenu::setCategory);
    connect(itemHandler, &itemhandler::appLaunch, this, &mainmenu::closemenu);

    cMenu = new contextmenu();
    connect(itemHandler, &itemhandler::requestContextMenu, cMenu, &contextmenu::show);

    loadSettings();
    loadUI();

    QStringList watchedDirs;
    // XDG data dirs, so Flatpak exports are included.
    QStringList dataDirs = XdgDirs::dataDirs();
    dataDirs.prepend(XdgDirs::dataHome());
    foreach (const QString &d, dataDirs) {
        QString apps = QDir::cleanPath(d) + "/applications/";
        if (QDir(apps).exists() && !watchedDirs.contains(apps))
            watchedDirs << apps;
    }
    appLdr = new apploader(watchedDirs);
    connect(appLdr, &apploader::appLoad, this, &mainmenu::reloadMenu);
    appLdr->load();

    //popup menu~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~
    pMenu = new QMenu;
    pMenu->addActions(itemlist);

    connect(this, &mainmenu::leftclicked, this, [this]{ showmenu(); });
    connect(this, &mainmenu::rightclicked, this, [this]{ popupMenuOnLauncher(pMenu, this, CenteredOnWidget); });

    if (!QDBusConnection::sessionBus().registerObject(QLatin1String(forestbus::mainmenu.path), this, QDBusConnection::ExportScriptableSlots))
        qCritical() << "Failed to register" << forestbus::mainmenu.path << "on DBus:" << QDBusConnection::sessionBus().lastError().message();
}

void mainmenu::togglemenu(const QString &activationToken){
    if(pBox->isVisible())
        closemenu();
    else
        showmenu(activationToken);
}

void mainmenu::showmenu(const QString &activationToken){
    allowClose = false;
    searchBox->setText("");
    itemHandler->setItemFocus(itemHandler->default_item_id);
    itemHandler->setSelectByMouse(false);
    setCategory(catIndexList.count()-1);
    pBox->showpopupActivated(activationToken);
    QTimer::singleShot(100, this, SLOT(setAllowClose()));
    QTimer::singleShot(100, itemHandler, SLOT(setAllowSelectByMouse()));
}

void mainmenu::closemenu(){
    if(!allowClose)
        return;

    pBox->closepopup();
}

void mainmenu::loadSettings(){
    settings->sync();
    setIcon(settings->value("menuicon", "/usr/share/forest/pics/logo-small.png").toString());
}

void mainmenu::loadUI(){
    QHBoxLayout *mainHLayout = new QHBoxLayout;
    mainHLayout->setContentsMargins(QMargins(0,0,0,0));
    mainHLayout->setSpacing(0);
    mainHLayout->addLayout(categoriesVLayout, 2);
    categoriesVLayout->setSpacing(0);

    QVBoxLayout *rightVLayout = new QVBoxLayout;
    rightVLayout->setContentsMargins(QMargins(0,0,0,0));
    rightVLayout->setSpacing(0);
    mainHLayout->addLayout(rightVLayout, 5);
    rightVLayout->addLayout(pagesLayout);
    rightVLayout->addWidget(searchBox);

    searchBox->setPlaceholderText("Search...");
    searchBox->setObjectName("mainMenuSearch");
    connect(searchBox, SIGNAL(textChanged(QString)), this, SLOT(search(QString)));

    pBox = new popup(mainHLayout, this, CenteredOnWidget);
    pBox->setObjectName("mainMenuPopup");
    //pBox->setFixedSize(500,500);
    connect(pBox, &popup::keypressed, this, &mainmenu::handleKeyPressed);
    // Route through closemenu()'s allowClose guard so the opening press can't close it.
    disconnect(pBox, &popup::outsideclicked, pBox, &popup::closepopup);
    connect(pBox, &popup::outsideclicked, this, &mainmenu::closemenu);
}

void mainmenu::reloadMenu(QMap<QString, QStringList> menuHash){
    QLayoutItem *child;
    while ((child = categoriesVLayout->takeAt(0)) != nullptr){
        delete child->widget();
        delete child;
    }
    while ((child = pagesLayout->takeAt(0)) != nullptr){
        delete child->widget();
        delete child;
    }

    catIndexList.clear();
    itemHandler->clear();

    loadMenu(menuHash);
}

void mainmenu::loadMenu(QMap<QString, QStringList> menuHash){
    QStringList cats = menuHash.keys();
    cats.removeOne("Everything");
    cats.append("Everything");
    int stackIndex = 0;
    foreach(QString category, cats){
        menuitem *categoryItem = itemHandler->newItem(category);
        QUuid catUuid = categoryItem->uuid();
        QList<menuitem*> itemList;
        menuHash[category].sort(Qt::CaseInsensitive);

        foreach(QString id, menuHash[category]){
            QString path = id.split(",").last();

            menuitem *appItem = itemHandler->newItem(path, APP, stackIndex);
            itemList.append(appItem);

        }
        menupage *categoryPage = new menupage(itemList);

        categoriesVLayout->addWidget(categoryItem);
        pagesLayout->addWidget(categoryPage);
        catIndexList[catUuid] = stackIndex;

        stackIndex++;
    }
    categoriesVLayout->addStretch(1);

    menuitem *pitem = itemHandler->newItem("/usr/share/forest/power-manager.desktop", LEFT_PANE_APP);
    categoriesVLayout->addWidget(pitem);

    pagesLayout->addWidget(new QWidget());
}

void mainmenu::search(QString text){
    //delete old search page
    int lastpage = pagesLayout->count()-1;
    if(pagesLayout->count() > catIndexList.count()){
        QLayoutItem *child;
        child = pagesLayout->takeAt(lastpage);
        delete child->widget();
        delete child;
    }

    QList<menuitem*> items = itemHandler->search(text);

    if(text != ""){
        menupage *searchPage = new menupage(items);
        pagesLayout->addWidget(searchPage);
    }
    else {
        searchBox->clearFocus();
    }

    //this will hit the seach page or the Everything page if no search text
    pagesLayout->setCurrentIndex(pagesLayout->count()-1);
}

void mainmenu::handleKeyPressed(QKeyEvent *event)
{
    int eventkey = event->key();

    switch (eventkey) {
    case Qt::Key_AltGr: return; break;
    case Qt::Key_Print: return; break;
    case Qt::Key_CapsLock: return; break;
    case Qt::Key_NumLock: return; break;
    case Qt::Key_Backspace:{
            QString text = searchBox->text();
            if (text != ""){
                text.chop(1);
                searchBox->setText(text);
                searchBox->setFocus();
            }
        }
        break;
    case Qt::Key_Return: itemHandler->activateCurrentItem(); break;
    case Qt::Key_Enter: itemHandler->activateCurrentItem(); break;
    case Qt::Key_Shift: return; break;
    case Qt::Key_Tab: return; break;
    case Qt::Key_Up: itemHandler->moveFocus(MOVE_UP); searchBox->clearFocus(); break;
    case Qt::Key_Down: itemHandler->moveFocus(MOVE_DOWN); searchBox->clearFocus(); break;
    case Qt::Key_Left: itemHandler->moveFocus(MOVE_LEFT); break;
    case Qt::Key_Right: itemHandler->moveFocus(MOVE_RIGHT); break;
    case Qt::Key_Escape: closemenu(); break;
    default: {
            searchBox->setText(event->text());
            searchBox->setFocus();
        }
        break;
    }
}

void mainmenu::setCategory(int index){
    pagesLayout->setCurrentIndex(index);
    itemHandler->setCategorySelected(catIndexList.key(index));
}
