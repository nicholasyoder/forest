// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"

#include "library/fstyleloader/fstyleloader.h"
#include "panelpages.h"
#include "settingsmanager.h"

#include <QAbstractItemDelegate>
#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFile>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTreeView>

namespace {

void processFor(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 10);
}

void applyRepoTheme(const QString &theme)
{
    const QString dir = QStringLiteral(TEST_THEMES_DIR);
    const QStringList chain = foresttheme::chain(dir, theme);
    QApplication::setStyle(new ForestOutlineStyle);
    QApplication::setPalette(foresttheme::palette(dir, chain, QApplication::style()->standardPalette()));
    qApp->setStyleSheet(foresttheme::stylesheet(dir, chain, {"settings", "shared"}));
    QIcon::setThemeName("Papirus-Dark");
}

// PANEL_SCREENSHOT_DIR saves what it looks like.
void shoot(QWidget &window, const QString &name)
{
    const QString dir = qEnvironmentVariable("PANEL_SCREENSHOT_DIR");
    if (!dir.isEmpty())
        window.grab().save(dir + "/" + name + ".png");
}

QStringList subtree(const QAbstractItemModel *model, const QModelIndex &parent = {})
{
    QStringList names;
    for (int row = 0; row < model->rowCount(parent); ++row) {
        const QModelIndex index = model->index(row, 0, parent);
        names.append(index.data().toString());
        for (const QString &child : subtree(model, index))
            names.append("  " + child);
    }
    return names;
}

QVariant stored(const QString &id, const QString &key)
{
    QSettings settings("Forest", panelconfig::instanceSettings(id));
    settings.sync();
    return settings.value(key);
}

QStringList savedIds()
{
    QSettings settings("Forest", "Panel");
    settings.sync();
    QStringList ids;
    for (const panelconfig::PluginEntry &entry : panelconfig::allApplets(panelconfig::readPanels(settings)))
        ids.append(entry.id);
    return ids;
}

void testLiveTree()
{
    {
        QSettings settings("Forest", "Panel");
        panelconfig::writeApplets(settings, "panel-1", {{"clock", "clock-1"}, {"taskbar", "taskbar-1"}, {"separator", "separator-1"}});
    }
    SettingsManager window;
    window.load_settings_ui();
    window.resize(1000, 800);
    window.show();
    window.open_path("desktop/panel-1");
    processFor(50);

    QTreeView *tree = window.findChild<QTreeView *>("settingsCategoryTree");
    QListWidget *list = window.findChild<QListWidget *>("appletList");
    EXPECT(tree && list, "panel page");
    if (!tree || !list)
        return;
    const auto pages = [&] { return subtree(tree->model()); };
    const auto rows = [&] {
        QStringList names;
        for (int i = 0; i < list->count(); ++i)
            names.append(list->item(i)->text());
        return names;
    };
    const auto current = [&] { return tree->currentIndex().data().toString(); };
    EXPECT(pages() == QStringList({"Desktop & Panel", "  Panel", "    Clock", "    Taskbar"}), "initial pages, in panel order");

    // Adding: offered again only if it can be on the panel several times.
    QMenu *menu = nullptr;
    for (QPushButton *button : window.findChildren<QPushButton *>())
        menu = button->menu() ? button->menu() : menu;
    const auto add = [&](const QString &name) {
        QMetaObject::invokeMethod(menu, "aboutToShow");
        for (QAction *action : menu->actions()) {
            if (action->text() == name) {
                const bool enabled = action->isEnabled();
                action->trigger();
                return enabled;
            }
        }
        return false;
    };
    EXPECT(menu && !add("Taskbar") && add("Clock") && add("Quick Launch"), "single applets offered once");
    EXPECT(savedIds() == QStringList({"clock-1", "taskbar-1", "separator-1", "clock-2", "quicklaunch-1"}), "added and saved");
    EXPECT(rows() == QStringList({"Clock 1", "Taskbar", "Separator", "Clock 2", "Quick Launch"}), "rows numbered");
    EXPECT(pages() == QStringList({"Desktop & Panel", "  Panel", "    Clock 1", "    Taskbar", "    Clock 2"}), "page added");
    EXPECT(current() == "Panel" && tree->isExpanded(tree->currentIndex()), "panel page still shown");
    processFor(50);
    shoot(window, "panel");

    // Each instance has its own settings.
    QMetaObject::invokeMethod(list->itemDelegate(), "gearClicked", Q_ARG(QString, "clock-2"));
    processFor(50);
    EXPECT(current() == "Clock 2", "gear opens that instance");
    const auto visibleCombo = [&] {
        for (QComboBox *combo : window.findChildren<QComboBox *>())
            if (combo->isVisible())
                return combo;
        return static_cast<QComboBox *>(nullptr);
    };
    QComboBox *format = visibleCombo();
    EXPECT(format && format->currentIndex() == 1, "12-hour by default");
    if (!format)
        return;
    format->setCurrentIndex(0);
    processFor(50);
    EXPECT(stored("clock-2", "12hour").toString() == "false" && !QFile::exists(panelconfig::instanceFile("clock-1")), "saved for one clock");
    window.open_path("desktop/panel-1/clock-1");
    processFor(50);
    EXPECT(current() == "Clock 1" && visibleCombo() && visibleCombo()->currentIndex() == 1, "the other clock is unaffected");

    // Reordering renumbers, and pages stay the same ones.
    window.open_path("desktop/panel-1/clock-2");
    list->insertItem(0, list->takeItem(3));
    for (QObject *child : list->children()) {
        if (qstrcmp(child->metaObject()->className(), "ReorderListener") == 0)
            QMetaObject::invokeMethod(child, "reordered");
    }
    EXPECT(savedIds().first() == "clock-2" && rows().first() == "Clock 1", "reordered");
    EXPECT(pages() == QStringList({"Desktop & Panel", "  Panel", "    Clock 1", "    Clock 2", "    Taskbar"}), "pages reordered");
    EXPECT(current() == "Clock 1" && visibleCombo() == format, "the open page follows its applet");

    // Removing the applet whose page is open, with an edit not saved yet.
    format->setCurrentIndex(1);
    QMetaObject::invokeMethod(list->itemDelegate(), "removeClicked", Q_ARG(int, 0));
    QMessageBox *box = window.findChild<QMessageBox *>();
    EXPECT(box && savedIds().contains("clock-2"), "asks before deleting settings");
    if (!box)
        return;
    box->reject();
    processFor(20);
    EXPECT(savedIds().contains("clock-2") && QFile::exists(panelconfig::instanceFile("clock-2")), "cancelled");
    QMetaObject::invokeMethod(list->itemDelegate(), "removeClicked", Q_ARG(int, 0));
    box = window.findChild<QMessageBox *>();
    if (box)
        box->accept();
    EXPECT(!savedIds().contains("clock-2") && current() == "Panel", "removed, back to the panel page");
    processFor(600);
    EXPECT(!QFile::exists(panelconfig::instanceFile("clock-2")), "settings deleted, not written back");
    EXPECT(pages() == QStringList({"Desktop & Panel", "  Panel", "    Clock", "    Taskbar"}), "page removed, number dropped");

    // Without settings of its own there's nothing to ask.
    QMetaObject::invokeMethod(list->itemDelegate(), "removeClicked", Q_ARG(int, rows().indexOf("Quick Launch")));
    EXPECT(!window.findChild<QMessageBox *>() && rows() == QStringList({"Clock", "Taskbar", "Separator"}), "removed right away");

    // Edited behind its back, down to a second panel.
    {
        QSettings settings("Forest", "Panel");
        panelconfig::writeApplets(settings, "panel-1", {{"taskbar", "taskbar-1"}});
        panelconfig::writeApplets(settings, "panel-2", {{"clock", "clock-1"}, {"sensors", "sensors-1"}});
    }
    window.OpenPage("desktop/panel-2/clock-1", {});
    EXPECT(pages() == QStringList({"Desktop & Panel", "  Panel 1", "    Taskbar", "  Panel 2", "    Clock", "    Sensor Monitor"}),
           "pages move between panels");
    EXPECT(current() == "Clock", "moved page opens");
    window.open_path("desktop/panel-2/sensors-1");
    processFor(100);
    shoot(window, "sensors");
}

// The named control of the open page.
template <typename T>
T *shownControl(const QWidget &window, const QString &name)
{
    for (T *widget : window.findChildren<T *>(name))
        if (widget->isVisible())
            return widget;
    return nullptr;
}

void testSeveralPanels()
{
    QSettings settings("Forest", "Panel");
    settings.clear();
    panelconfig::writeApplets(settings, "panel-1", {{"taskbar", "taskbar-1"}, {"clock", "clock-1"}});
    settings.sync();
    SettingsManager window;
    window.load_settings_ui();
    window.resize(1000, 800);
    window.show();
    window.open_path("desktop/panel-1");
    processFor(50);

    QTreeView *tree = window.findChild<QTreeView *>("settingsCategoryTree");
    const auto pages = [&] { return subtree(tree->model()); };
    const auto current = [&] { return tree->currentIndex().data().toString(); };
    const auto button = [&](const QString &name) { return shownControl<QPushButton>(window, name); };
    const auto positions = [&] {
        QComboBox *combo = shownControl<QComboBox>(window, "panelPosition");
        return QStringList{combo->currentText(), combo->itemText(0), combo->itemText(1)};
    };
    const auto list = [&] { return shownControl<QListWidget>(window, "appletList"); };
    const auto edges = [&] {
        settings.sync();
        QStringList names;
        for (const panelconfig::PanelEntry &panel : panelconfig::readPanels(settings))
            names.append(settings.value(panel.id + "/position").toString());
        return names;
    };
    if (!button("addPanel") || !button("removePanel") || !list()) {
        EXPECT(false, "panel page");
        return;
    }
    EXPECT(button("addPanel")->isEnabled() && !button("removePanel")->isEnabled(), "one panel can't be removed");
    EXPECT(positions() == QStringList({"Bottom", "Top", "Bottom"}), "free edges");

    button("addPanel")->click();
    processFor(50);
    EXPECT(pages() == QStringList({"Desktop & Panel", "  Panel 1", "    Taskbar", "    Clock", "  Panel 2"}), "panel added");
    EXPECT(current() == "Panel 2" && list() && list()->count() == 0, "new panel opens");
    EXPECT(!button("addPanel")->isEnabled() && button("removePanel")->isEnabled(), "no edge left");
    EXPECT(positions() == QStringList({"Top", "Top", "Bottom (swaps with Panel 1)"}), "occupied edge");
    shoot(window, "panel-2");

    shownControl<QComboBox>(window, "panelPosition")->setCurrentIndex(1);
    processFor(50);
    EXPECT(edges() == QStringList({"Top", "Bottom"}), "swapped");
    EXPECT(positions() == QStringList({"Bottom", "Top (swaps with Panel 1)", "Bottom"}), "relabelled");

    // Moving an applet, whose page has an edit not saved yet.
    window.open_path("desktop/panel-1/clock-1");
    processFor(50);
    QComboBox *format = nullptr;
    for (QComboBox *combo : window.findChildren<QComboBox *>())
        format = combo->isVisible() ? combo : format;
    window.open_path("desktop/panel-1");
    processFor(50);
    shoot(window, "panel-1");
    format->setCurrentIndex(0);
    QMetaObject::invokeMethod(list()->itemDelegate(), "moveClicked", Q_ARG(QString, "clock-1"), Q_ARG(QPoint, QPoint(10, 10)));
    QMenu *menu = nullptr;
    for (QMenu *candidate : window.findChildren<QMenu *>("moveAppletMenu"))
        menu = candidate->isVisible() ? candidate : menu;
    EXPECT(menu && menu->actions().size() == 1 && menu->actions().first()->text() == "Move to Panel 2", "other panels offered");
    if (!menu)
        return;
    menu->actions().first()->trigger();
    menu->close();
    processFor(50);
    EXPECT(pages() == QStringList({"Desktop & Panel", "  Panel 1", "    Taskbar", "  Panel 2", "    Clock"}), "page moved");
    EXPECT(savedIds() == QStringList({"taskbar-1", "clock-1"}) && list()->count() == 1 && current() == "Panel 1", "applet moved");
    EXPECT(stored("clock-1", "12hour").toString() == "false", "settings and pending edit kept");

    // Removing the panel from its own page.
    window.open_path("desktop/panel-2");
    processFor(50);
    button("removePanel")->click();
    QMessageBox *box = window.findChild<QMessageBox *>();
    EXPECT(box && box->text().contains("Panel 2"), "asks first");
    if (!box)
        return;
    box->accept();
    processFor(600);
    EXPECT(pages() == QStringList({"Desktop & Panel", "  Panel", "    Taskbar"}) && current() == "Panel", "panel removed");
    EXPECT(savedIds() == QStringList{"taskbar-1"} && !QFile::exists(panelconfig::instanceFile("clock-1")), "applets and settings removed");
    settings.sync();
    EXPECT(!settings.childGroups().contains("panel-2"), "no leftovers");
    EXPECT(button("addPanel")->isEnabled() && !button("removePanel")->isEnabled()
           && positions() == QStringList({"Top", "Top", "Bottom"}), "remaining page up to date");
}

void testSearchPages()
{
    const QHash<QString, panelpages::Module> modules{
        {"", {"p.so", {{}, "Panel", "", 20, {}}}}, {"clock", {"c.so", {{}, "Clock", "", 0, {}}}}};
    const QList<panelconfig::PluginEntry> clocks{{"clock", "clock-1"}, {"systray", "systray-1"}, {"clock", "clock-3"}};
    const auto names = [&](const QList<panelconfig::PanelEntry> &panels) {
        QStringList list;
        for (const settings_page_info &page : panelpages::searchPages(panelpages::pages(panels, modules)))
            list.append(page.path + "=" + page.name);
        return list;
    };
    EXPECT(names({{"panel-1", clocks}}) == QStringList({"desktop/panel-1=Panel", "desktop/panel-1/clock-1=Clock 1",
                                                       "desktop/panel-1/clock-3=Clock 2"}), "one panel");
    EXPECT(names({{"panel-3", clocks}, {"panel-1", {{"clock", "clock-2"}}}})
               == QStringList({"desktop/panel-3=Panel 1", "desktop/panel-3/clock-1=Clock 1 – Panel 1",
                               "desktop/panel-3/clock-3=Clock 2 – Panel 1", "desktop/panel-1=Panel 2",
                               "desktop/panel-1/clock-2=Clock – Panel 2"}), "several panels");
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:");
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    QApplication app(argc, argv);
    applyRepoTheme("Round-Dark");
    testSearchPages();
    testLiveTree();
    testSeveralPanels();
    return foresttest::finish("panel_settings_test");
}
