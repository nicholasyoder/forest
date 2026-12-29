// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MAINMENU_H
#define MAINMENU_H

#include <QLineEdit>
#include <QList>
#include <QPointer>

#include "appusage.h"
#include "contextmenu.h"
#include "menulist.h"
#include "menusearch.h"
#include "panelbutton.h"
#include "panelpluginterface.h"
#include "popup.h"

class MainMenuFactory;

class mainmenu : public panelbutton, public PanelApplet
{
    Q_OBJECT

public:
    mainmenu(MainMenuFactory *factory, const PanelAppletContext &context, QWidget *parent = nullptr);
    ~mainmenu() override;

    QWidget *widget() override { return this; }
    void reloadSettings() override;

    bool isMenuVisible() const { return pBox && pBox->isVisible(); }
    void showmenu(const QString &activationToken = QString());
    void closemenu();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void loadUI();
    void loadMenu();
    void search(const QString &text);
    void selectCategory(int row);

    bool handleKey(int key);
    void highlight(MenuList *list, int row);
    MenuList *highlightedList() const;
    void moveHighlight(int step);

    void activate(MenuList *list, int row);
    void launchApp(const MenuEntry &entry);
    void drag(MenuList *list, int row);

    QPointer<MainMenuFactory> m_factory;
    AppIndex *apps = nullptr; // host-owned
    MenuSearch menuSearch;

    popup *pBox = nullptr;
    contextmenu *cMenu = nullptr;
    MenuList *categoryList = nullptr;
    MenuList *powerList = nullptr;
    MenuList *resultList = nullptr;
    QLineEdit *searchBox = nullptr;

    QList<QList<MenuEntry>> categoryApps; // by categoryList row; the last one is everything
    bool settingsPagesLoaded = false;
    bool composing = false;  // an input method has uncommitted text
    bool allowClose = false; // keep Ctrl+Esc from closing the menu as soon as it's shown
};

class MainMenuFactory : public QObject, public PanelAppletFactory
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.panel.mainmenu")
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "mainmenu.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    ~MainMenuFactory() override;

    PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) override;
    void unregisterInstance(mainmenu *instance);

    // Shared by every instance.
    AppUsage *usage();

public slots:
    // D-Bus (hotkeys) passes an xdg-activation token for keyboard focus.
    Q_SCRIPTABLE void togglemenu(const QString &activationToken = QString());
    Q_SCRIPTABLE void showmenu(const QString &activationToken = QString());
    Q_SCRIPTABLE void closemenu();

private:
    void syncDbusRegistration();

    QList<QPointer<mainmenu>> m_instances;
    AppUsage *m_usage = nullptr;
    bool m_dbusRegistered = false;
};

#endif // MAINMENU_H
