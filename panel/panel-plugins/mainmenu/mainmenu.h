// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MAINMENU_H
#define MAINMENU_H

#include <QLineEdit>
#include <QList>
#include <QPointer>
#include <QStackedLayout>

#include "apploader.h"
#include "contextmenu.h"
#include "itemhandler.h"
#include "menuitem.h"
#include "menupage.h"
#include "panelbutton.h"
#include "panelpluginterface.h"
#include "popup.h"

class MainMenuFactory;

class mainmenu : public panelbutton, public PanelApplet
{
    Q_OBJECT

public:
    explicit mainmenu(MainMenuFactory *factory, QWidget *parent = nullptr);
    ~mainmenu() override;

    QWidget *widget() override { return this; }

    bool isMenuVisible() const { return pBox && pBox->isVisible(); }
    void togglemenu(const QString &activationToken = QString());
    void showmenu(const QString &activationToken = QString());
    void closemenu();

private slots:
    void loadSettings();
    void loadUI();
    void reloadMenu(QMap<QString, QStringList> menuHash);
    void loadMenu(QMap<QString, QStringList> menuHash);
    void search(QString text);
    void handleKeyPressed(QKeyEvent *event);
    void setCategory(int index);
    void setAllowClose() { allowClose = true; }

private:
    QPointer<MainMenuFactory> m_factory;
    QSettings *settings = new QSettings("Forest", "Main Menu", this);

    popup *pBox = nullptr;
    contextmenu *cMenu = nullptr;
    QStackedLayout *pagesLayout = new QStackedLayout;
    QVBoxLayout *categoriesVLayout = new QVBoxLayout;
    QLineEdit *searchBox = new QLineEdit;

    apploader *appLdr = nullptr;
    QHash<QUuid, int> catIndexList;

    bool allowClose = false; // keep Ctrl+Esc from closing the menu as soon as it's shown
    itemhandler *itemHandler = nullptr;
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

public slots:
    // D-Bus (hotkeys) passes an xdg-activation token for keyboard focus.
    Q_SCRIPTABLE void togglemenu(const QString &activationToken = QString());
    Q_SCRIPTABLE void showmenu(const QString &activationToken = QString());
    Q_SCRIPTABLE void closemenu();

private:
    void syncDbusRegistration();

    QList<QPointer<mainmenu>> m_instances;
    bool m_dbusRegistered = false;
};

#endif // MAINMENU_H
