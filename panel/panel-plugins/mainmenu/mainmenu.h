// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MAINMENU_H
#define MAINMENU_H

#include <QStackedLayout>
#include <QMenu>
#include <QLineEdit>

#include "panelpluginterface.h"
#include "popup.h"
#include "panelbutton.h"
#include "menuitem.h"
#include "menupage.h"

#include "apploader.h"
#include "itemhandler.h"
#include "contextmenu.h"

class mainmenu : public panelbutton, panelpluginterface
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.panel.mainmenu")
    Q_PLUGIN_METADATA(IID "forest.panel.mainmenu.plugin" FILE "mainmenu.json")
    Q_INTERFACES(panelpluginterface)

public:
    mainmenu();
    ~mainmenu();

    void setupPlug(QBoxLayout *layout, QList<QAction*> itemlist);
    void closePlug(){this->close(); deleteLater();}

public slots:
    // D-Bus (hotkeys) passes an xdg-activation token for keyboard focus.
    Q_SCRIPTABLE void togglemenu(const QString &activationToken = QString());
    Q_SCRIPTABLE void showmenu(const QString &activationToken = QString());
    Q_SCRIPTABLE void closemenu();

private slots:
    void loadSettings();
    void loadUI();
    void reloadMenu(QMap<QString, QStringList> menuHash);
    void loadMenu(QMap<QString, QStringList> menuHash);
    void search(QString text);
    void handleKeyPressed(QKeyEvent *event);
    void setCategory(int index);
    void setAllowClose(){allowClose = true;}

private:
    QSettings *settings = new QSettings("Forest","Main Menu", this);

    popup *pBox = nullptr;
    QMenu *pMenu = nullptr;
    contextmenu *cMenu = nullptr;
    QStackedLayout *pagesLayout = new QStackedLayout;
    QVBoxLayout *categoriesVLayout = new QVBoxLayout;
    QLineEdit *searchBox = new QLineEdit;

    apploader *appLdr = nullptr;
    QHash<QUuid, int> catIndexList;

    bool allowClose = false;//nasty hack to keep Ctrl+Esc from making the menu go away as soon as it's shown

    itemhandler *itemHandler = nullptr;
};

#endif // MAINMENU_H
