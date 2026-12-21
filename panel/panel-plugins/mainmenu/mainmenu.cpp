// SPDX-License-Identifier: LGPL-3.0-or-later

#include "mainmenu.h"
#include "appindex.h"
#include "forestbus.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QTimer>

namespace {

// First match wins, so an app is listed under one category only.
QString menuCategory(const QStringList &categories){
    // TODO: make this configurable
    static const std::pair<QString, QString> menuCategories[] = {
        {"Utility", "Utility"}, {"AudioVideo", "Multimedia"}, {"Development", "Development"},
        {"Education", "Education"}, {"Game", "Games"}, {"Graphics", "Graphics"},
        {"Network", "Network"}, {"Office", "Office"}, {"Settings", "Settings"}, {"System", "System"},
    };
    for (const auto &[category, title] : menuCategories) {
        if (categories.contains(category))
            return title;
    }
    return "Other";
}

} // namespace

mainmenu::mainmenu(MainMenuFactory *factory, AppIndex *appIndex, QWidget *parent)
    : panelbutton(Icon, parent), m_factory(factory), apps(appIndex) {
    itemHandler = new itemhandler();
    connect(itemHandler, &itemhandler::categorySelect, this, &mainmenu::setCategory);
    connect(itemHandler, &itemhandler::appLaunch, this, &mainmenu::closemenu);

    cMenu = new contextmenu();
    connect(itemHandler, &itemhandler::requestContextMenu, cMenu, &contextmenu::show);

    loadSettings();
    loadUI();

    if (apps)
        connect(apps, &AppIndex::changed, this, &mainmenu::reloadMenu);
    loadMenu();

    connect(this, &mainmenu::leftclicked, this, [this]{ showmenu(); });
}

mainmenu::~mainmenu(){
    if (m_factory)
        m_factory->unregisterInstance(this);
    delete itemHandler;
    delete pBox;
    delete cMenu;
}

MainMenuFactory::~MainMenuFactory(){
    if (m_dbusRegistered) {
        QDBusConnection::sessionBus().unregisterObject(QLatin1String(forestbus::mainmenu.path));
        m_dbusRegistered = false;
    }
}

PanelApplet *MainMenuFactory::create(const PanelAppletContext &context, QWidget *parent){
    auto *applet = new mainmenu(this, context.appIndex, parent);
    m_instances.append(applet);
    syncDbusRegistration();
    return applet;
}

void MainMenuFactory::unregisterInstance(mainmenu *instance){
    m_instances.removeAll(instance);
    m_instances.removeAll(nullptr);
    syncDbusRegistration();
}

void MainMenuFactory::syncDbusRegistration(){
    const bool needObject = !m_instances.isEmpty();
    if (needObject && !m_dbusRegistered) {
        if (QDBusConnection::sessionBus().registerObject(
                QLatin1String(forestbus::mainmenu.path), this, QDBusConnection::ExportScriptableSlots)) {
            m_dbusRegistered = true;
        } else {
            qCritical() << "Failed to register" << forestbus::mainmenu.path
                        << "on DBus:" << QDBusConnection::sessionBus().lastError().message();
        }
    } else if (!needObject && m_dbusRegistered) {
        QDBusConnection::sessionBus().unregisterObject(QLatin1String(forestbus::mainmenu.path));
        m_dbusRegistered = false;
    }
}

void MainMenuFactory::togglemenu(const QString &activationToken){
    bool anyOpen = false;
    for (const QPointer<mainmenu> &inst : std::as_const(m_instances)) {
        if (inst && inst->isMenuVisible()) {
            inst->closemenu();
            anyOpen = true;
        }
    }
    if (!anyOpen)
        showmenu(activationToken);
}

void MainMenuFactory::showmenu(const QString &activationToken){
    if (mainmenu *target = pickPanelAppletTarget(m_instances))
        target->showmenu(activationToken);
}

void MainMenuFactory::closemenu(){
    for (const QPointer<mainmenu> &inst : std::as_const(m_instances)) {
        if (inst)
            inst->closemenu();
    }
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
    connect(searchBox, &QLineEdit::textChanged, this, &mainmenu::search);

    pBox = new popup(mainHLayout, this, CenteredOnWidget);
    pBox->setObjectName("mainMenuPopup");
    //pBox->setFixedSize(500,500);
    connect(pBox, &popup::keypressed, this, &mainmenu::handleKeyPressed);
    // Route through closemenu()'s allowClose guard so the opening press can't close it.
    disconnect(pBox, &popup::outsideclicked, pBox, &popup::closepopup);
    connect(pBox, &popup::outsideclicked, this, &mainmenu::closemenu);
}

void mainmenu::reloadMenu(){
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

    loadMenu();
    if (isMenuVisible())
        search(searchBox->text());
}

void mainmenu::loadMenu(){
    QMap<QString, QList<XdgDesktopFile>> menu; // already in name order
    QList<XdgDesktopFile> everything;
    if (apps) {
        for (const AppEntry &app : apps->apps()) {
            if (!app.visible)
                continue;
            menu[menuCategory(app.file.categories())].append(app.file);
            everything.append(app.file);
        }
    }

    int stackIndex = 0;
    auto addCategory = [&](const QString &category, const QList<XdgDesktopFile> &files){
        menuitem *categoryItem = itemHandler->newCategoryItem(category);
        QList<menuitem*> itemList;
        for (const XdgDesktopFile &file : files)
            itemList.append(itemHandler->newAppItem(file, APP, stackIndex));

        categoriesVLayout->addWidget(categoryItem);
        pagesLayout->addWidget(new menupage(itemList));
        catIndexList[categoryItem->uuid()] = stackIndex;
        stackIndex++;
    };
    for (auto it = menu.cbegin(); it != menu.cend(); ++it)
        addCategory(it.key(), it.value());
    addCategory("Everything", everything);
    categoriesVLayout->addStretch(1);

    XdgDesktopFile power;
    power.load("/usr/share/forest/power-manager.desktop");
    menuitem *pitem = itemHandler->newAppItem(power, LEFT_PANE_APP);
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
