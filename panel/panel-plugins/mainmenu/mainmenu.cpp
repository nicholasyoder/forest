// SPDX-License-Identifier: LGPL-3.0-or-later

#include "mainmenu.h"
#include "fileops.h"
#include "foreigntoplevelhandle.h"
#include "forestbus.h"
#include "panelconfig.h"
#include "settings_plugin_interface.h"
#include "topleveltracker.h"
#include "xdgactivation.h"

#include <QClipboard>
#include <QDBusConnection>
#include <QDBusError>
#include <QDrag>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputMethod>
#include <QKeyEvent>
#include <QMimeData>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

#include <qt6xdg/XdgIcon>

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

QIcon categoryIcon(const QString &category){
    static const QHash<QString, QString> names = {
        {"Network", "applications-internet"}, {"Utility", "applications-accessories"},
        {"Settings", "preferences-system"}, {"Everything", "applications-other"},
    };
    return XdgIcon::fromTheme(names.value(category, "applications-" + category.toLower()));
}

// "Power" isn't an installed application, but is listed and searched like one.
AppEntry powerApp(){
    AppEntry app;
    app.id = "power-manager.desktop";
    app.file.load("/usr/share/forest/power-manager.desktop");
    app.name = app.file.name();
    app.visible = true;
    return app;
}

// Every settings page except those of applets that aren't on the panel, which
// Forest Settings hides too.
QList<settings_page_info> availableSettingsPages(){
    QSettings panelSettings("Forest", "Panel");
    QSet<QString> active;
    for (const panelconfig::PluginEntry &entry : panelconfig::readPlugins(panelSettings))
        active.insert(entry.name);

    QSet<QString> hidden;
    const QDir appletDir(panelconfig::defaultAppletDir());
    for (const QString &file : appletDir.entryList({"lib*.so"}, QDir::Files)) {
        if (active.contains(panelconfig::appletNameFromLibraryFile(file)))
            continue;
        if (const auto info = pluginloader::readMetadata(appletDir.filePath(file), QLatin1String(FOREST_PANEL_APPLET_FACTORY_IID)))
            hidden.insert(info->value("settings").toString());
    }

    QList<settings_page_info> pages = settingspages::scan(QStringLiteral(FOREST_LIB_DIR "/settings"),
                                                          QLatin1String(FOREST_SETTINGS_PLUGIN_IID));
    pages.removeIf([&hidden](const settings_page_info &page){ return hidden.contains(page.path); });
    return pages;
}

} // namespace

mainmenu::mainmenu(MainMenuFactory *factory, const PanelAppletContext &context, QWidget *parent)
    : panelbutton(Icon, parent), m_factory(factory), apps(context.appIndex),
      menuSearch(context.appIndex, factory->usage(), context.toplevelTracker)
{
    XdgActivation::instance(); // binds asynchronously; must be ready by the first launch
    cMenu = new contextmenu();
    setIcon(QSettings("Forest", "Main Menu").value("menuicon", "/usr/share/forest/pics/logo-small.png").toString());

    loadUI();
    loadMenu();
    if (apps) {
        connect(apps, &AppIndex::changed, this, [this]{
            loadMenu();
            search(searchBox->text());
        });
    }
    connect(this, &mainmenu::leftclicked, this, [this]{ showmenu(); });
}

mainmenu::~mainmenu(){
    if (m_factory)
        m_factory->unregisterInstance(this);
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
    auto *applet = new mainmenu(this, context, parent);
    m_instances.append(applet);
    syncDbusRegistration();
    return applet;
}

void MainMenuFactory::unregisterInstance(mainmenu *instance){
    m_instances.removeAll(instance);
    m_instances.removeAll(nullptr);
    if (m_instances.isEmpty() && m_usage)
        m_usage->flush();
    syncDbusRegistration();
}

AppUsage *MainMenuFactory::usage(){
    if (!m_usage)
        m_usage = new AppUsage(this);
    return m_usage;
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

void mainmenu::showmenu(const QString &activationToken){
    allowClose = false;
    if (composing)
        QGuiApplication::inputMethod()->reset();
    composing = false;
    searchBox->clear();
    search(QString());
    for (MenuList *list : {categoryList, powerList, resultList})
        list->resetMouse();
    searchBox->setFocus();
    pBox->showpopupActivated(activationToken);
    QTimer::singleShot(100, this, [this]{ allowClose = true; });
}

void mainmenu::closemenu(){
    if(!allowClose)
        return;

    pBox->closepopup();
}

void mainmenu::loadUI(){
    categoryList = new MenuList("mainMenuCategories", true);
    powerList = new MenuList("mainMenuCategories", true);
    resultList = new MenuList("mainMenuList");
    searchBox = new QLineEdit;
    searchBox->setPlaceholderText("Search...");
    searchBox->setObjectName("mainMenuSearch");
    searchBox->installEventFilter(this);
    connect(searchBox, &QLineEdit::textChanged, this, &mainmenu::search);

    for (MenuList *list : {categoryList, powerList, resultList}) {
        connect(list, &MenuList::hovered, this, [this, list](int row){ highlight(list, row); });
        connect(list, &MenuList::rowClicked, this, [this, list](int row){ activate(list, row); });
        connect(list, &MenuList::dragStarted, this, [this, list](int row){ drag(list, row); });
        connect(list, &MenuList::contextMenuRequested, this, [this, list](int row, const QPoint &pos){
            const MenuEntry *entry = list->menuModel()->entry(row);
            if (entry && entry->kind == MenuEntry::App) {
                const bool installed = apps && apps->app(entry->key); // "Power" isn't
                cMenu->show(entry->file, installed ? entry->key : entry->file.fileName(), list->viewport(), pos);
            }
        });
    }

    auto *leftLayout = new QVBoxLayout;
    leftLayout->setSpacing(0);
    leftLayout->addWidget(categoryList);
    leftLayout->addStretch(1);
    leftLayout->addWidget(powerList);

    auto *rightLayout = new QVBoxLayout;
    rightLayout->setSpacing(0);
    rightLayout->addWidget(resultList, 1);
    rightLayout->addWidget(searchBox);

    auto *mainLayout = new QHBoxLayout;
    mainLayout->setContentsMargins(QMargins(0,0,0,0));
    mainLayout->setSpacing(0);
    mainLayout->addLayout(leftLayout, 2);
    mainLayout->addLayout(rightLayout, 5);

    pBox = new popup(mainLayout, this, CenteredOnWidget);
    pBox->setObjectName("mainMenuPopup");
    // Route through closemenu()'s allowClose guard so the opening press can't close it.
    disconnect(pBox, &popup::outsideclicked, pBox, &popup::closepopup);
    connect(pBox, &popup::outsideclicked, this, &mainmenu::closemenu);
}

void mainmenu::loadMenu(){
    QList<AppEntry> searchable;
    QMap<QString, QList<MenuEntry>> menu; // already in name order
    QList<MenuEntry> everything;
    const AppEntry power = powerApp();
    if (apps) {
        QSet<QString> installed{power.id};
        for (const AppEntry &app : apps->apps()) {
            installed.insert(app.id);
            if (!app.visible)
                continue;
            const MenuEntry entry = MenuSearch::appEntry(app);
            menu[menuCategory(app.file.categories())].append(entry);
            everything.append(entry);
            searchable.append(app);
        }
        if (m_factory)
            m_factory->usage()->prune(installed);
    }
    searchable.append(power);
    menuSearch.setApps(searchable);

    QList<MenuEntry> categories;
    categoryApps.clear();
    const auto addCategory = [&](const QString &title, const QList<MenuEntry> &entries){
        categories.append({MenuEntry::Category, title, title, {}, categoryIcon(title), {}, {}});
        categoryApps.append(entries);
    };
    for (auto it = menu.cbegin(); it != menu.cend(); ++it)
        addCategory(it.key(), it.value());
    addCategory("Everything", everything);

    for (MenuList *list : {categoryList, powerList, resultList})
        list->menuModel()->clearIconCache();
    categoryList->menuModel()->setEntries(categories);
    powerList->menuModel()->setEntries({MenuSearch::appEntry(power)});
    selectCategory(categoryApps.size() - 1);
}

void mainmenu::search(const QString &text){
    if (text.trimmed().isEmpty()) {
        selectCategory(categoryApps.size() - 1); // Everything
        return;
    }

    if (!settingsPagesLoaded) {
        settingsPagesLoaded = true; // for good: changing applets recreates the menu
        menuSearch.setSettingsPages(availableSettingsPages());
    }
    const QList<MenuEntry> results = menuSearch.search(text);
    categoryList->setCheckedRow(categoryApps.size() - 1);
    resultList->menuModel()->setEntries(results);
    resultList->scrollToTop();
    highlight(resultList, results.isEmpty() ? -1 : 0);
}

void mainmenu::selectCategory(int row){
    categoryList->setCheckedRow(row);
    resultList->menuModel()->setEntries(categoryApps.value(row));
    resultList->scrollToTop();
    highlight(nullptr, -1);
}

bool mainmenu::eventFilter(QObject *watched, QEvent *event){
    if (watched == searchBox) {
        if (event->type() == QEvent::InputMethod)
            composing = !static_cast<QInputMethodEvent*>(event)->preeditString().isEmpty();
        else if (event->type() == QEvent::KeyPress && !composing)
            return handleKey(static_cast<QKeyEvent*>(event)->key());
    }
    return panelbutton::eventFilter(watched, event);
}

// Returns whether the key was used; the search box gets the rest.
bool mainmenu::handleKey(int key){
    MenuList *list = highlightedList();
    switch (key) {
    case Qt::Key_Up: moveHighlight(-1); return true;
    case Qt::Key_Down: moveHighlight(1); return true;
    case Qt::Key_PageUp:
    case Qt::Key_PageDown: {
        const int last = resultList->menuModel()->rowCount() - 1;
        const int page = key == Qt::Key_PageUp ? -resultList->rowsPerPage() : resultList->rowsPerPage();
        if (last >= 0)
            highlight(resultList, qBound(0, qMax(0, resultList->highlightedRow()) + page, last));
        return true;
    }
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (list)
            activate(list, list->highlightedRow());
        return true;
    case Qt::Key_Escape: closemenu(); return true;
    case Qt::Key_Tab:
    case Qt::Key_Backtab: return true; // focus stays in the search box
    case Qt::Key_Left:
    case Qt::Key_Right:
        if (!searchBox->text().isEmpty())
            return false; // moves the text cursor
        if (key == Qt::Key_Left && list == resultList) {
            highlight(categoryList, categoryList->checkedRow());
        } else if (key == Qt::Key_Right && list == categoryList) {
            selectCategory(list->highlightedRow());
            highlight(resultList, 0);
        }
        return true;
    default: return false;
    }
}

MenuList *mainmenu::highlightedList() const {
    for (MenuList *list : {categoryList, powerList, resultList})
        if (list->highlightedRow() >= 0) return list;
    return nullptr;
}

// Only one row in the whole menu is highlighted at a time.
void mainmenu::highlight(MenuList *list, int row){
    for (MenuList *other : {categoryList, powerList, resultList})
        other->setHighlightedRow(other == list ? row : -1);
}

void mainmenu::moveHighlight(int step){
    // Up and Down wrap within the results, or within the left column.
    QList<std::pair<MenuList*, int>> rows;
    const auto addRows = [&rows](MenuList *list){
        for (int row = 0; row < list->menuModel()->rowCount(); ++row)
            rows.append({list, row});
    };
    MenuList *current = highlightedList();
    if (current == resultList || !searchBox->text().trimmed().isEmpty()) {
        addRows(resultList);
    } else {
        addRows(categoryList);
        addRows(powerList);
    }
    if (rows.isEmpty())
        return;

    qsizetype i = current ? rows.indexOf({current, current->highlightedRow()}) : -1;
    if (i < 0)
        i = step > 0 ? 0 : rows.size() - 1;
    else
        i = (i + step + rows.size()) % rows.size();
    highlight(rows[i].first, rows[i].second);
    rows[i].first->scrollTo(rows[i].first->menuModel()->index(rows[i].second));
}

void mainmenu::activate(MenuList *list, int row){
    const MenuEntry *found = list->menuModel()->entry(row);
    if (!found)
        return;
    const MenuEntry entry = *found; // the model may change below

    switch (entry.kind) {
    case MenuEntry::Category:
        searchBox->clear();
        selectCategory(row);
        return;
    case MenuEntry::App:
        launchApp(entry);
        return;
    case MenuEntry::SettingsPage:
        XdgActivation::instance()->request(pBox); // before the menu hides
        closemenu();
        XdgActivation::instance()->launch("forest-settings", {entry.key.section(':', 1)});
        return;
    case MenuEntry::Window:
        closemenu();
        // Null if it closed meanwhile. Not qobject_cast: each plugin has its own copy of the class.
        if (entry.window)
            static_cast<ForeignToplevelHandle*>(entry.window.data())->activate();
        return;
    case MenuEntry::Calculation:
        QGuiApplication::clipboard()->setText(entry.text); // needs the menu's keyboard focus
        closemenu();
        return;
    }
}

void mainmenu::launchApp(const MenuEntry &entry){
    XdgActivation::instance()->request(pBox); // before the menu hides
    closemenu();
    if (m_factory)
        m_factory->usage()->recordLaunch(entry.key);
    XdgActivation::instance()->launch([file = entry.file]{ file.startDetached(); });
}

void mainmenu::drag(MenuList *list, int row){
    const MenuEntry *entry = list->menuModel()->entry(row);
    if (!entry || entry->kind != MenuEntry::App)
        return;
    const QUrl url = QUrl::fromLocalFile(entry->file.fileName());

    auto *data = new QMimeData;
    data->setText(url.toString());
    data->setUrls({url});
    data->setData(fileops::trustedLauncherMime, QByteArray());
    auto *drag = new QDrag(this);
    drag->setMimeData(data);
    const QPixmap pixmap = entry->file.icon().pixmap(48, 48);
    if (!pixmap.isNull()) {
        drag->setPixmap(pixmap);
        drag->setHotSpot(QPoint(pixmap.width()/2, pixmap.height()/2) / pixmap.devicePixelRatio());
    }
    // Default is MoveAction, which made the desktop move the .desktop file
    drag->exec(Qt::CopyAction);
}
