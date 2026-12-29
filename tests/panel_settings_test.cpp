// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"

#include "library/fstyleloader/fstyleloader.h"
#include "panelpages.h"
#include "settingsmanager.h"

#include <QAbstractItemDelegate>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSlider>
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
    window.open_path("panels/panel-1");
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
    EXPECT(pages() == QStringList({"Panels", "  Bottom panel", "    Clock", "    Taskbar"}), "initial pages, in panel order");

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
    EXPECT(pages() == QStringList({"Panels", "  Bottom panel", "    Clock 1", "    Taskbar", "    Clock 2"}), "page added");
    EXPECT(current() == "Bottom panel" && tree->isExpanded(tree->currentIndex()), "panel page still shown");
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
    window.open_path("panels/panel-1/clock-1");
    processFor(50);
    EXPECT(current() == "Clock 1" && visibleCombo() && visibleCombo()->currentIndex() == 1, "the other clock is unaffected");

    // Reordering renumbers, and pages stay the same ones.
    window.open_path("panels/panel-1/clock-2");
    list->insertItem(0, list->takeItem(3));
    for (QObject *child : list->children()) {
        if (qstrcmp(child->metaObject()->className(), "ReorderListener") == 0)
            QMetaObject::invokeMethod(child, "reordered");
    }
    EXPECT(savedIds().first() == "clock-2" && rows().first() == "Clock 1", "reordered");
    EXPECT(pages() == QStringList({"Panels", "  Bottom panel", "    Clock 1", "    Clock 2", "    Taskbar"}), "pages reordered");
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
    EXPECT(!savedIds().contains("clock-2") && current() == "Bottom panel", "removed, back to the panel page");
    processFor(600);
    EXPECT(!QFile::exists(panelconfig::instanceFile("clock-2")), "settings deleted, not written back");
    EXPECT(pages() == QStringList({"Panels", "  Bottom panel", "    Clock", "    Taskbar"}), "page removed, number dropped");

    // Without settings of its own there's nothing to ask.
    QMetaObject::invokeMethod(list->itemDelegate(), "removeClicked", Q_ARG(int, rows().indexOf("Quick Launch")));
    EXPECT(!window.findChild<QMessageBox *>() && rows() == QStringList({"Clock", "Taskbar", "Separator"}), "removed right away");

    // Edited behind its back, down to a second panel.
    {
        QSettings settings("Forest", "Panel");
        panelconfig::writeApplets(settings, "panel-1", {{"taskbar", "taskbar-1"}});
        panelconfig::writeApplets(settings, "panel-2", {{"clock", "clock-1"}, {"sensors", "sensors-1"}});
    }
    window.OpenPage("panels/panel-2/clock-1", {});
    EXPECT(pages() == QStringList({"Panels", "  Bottom panel", "    Taskbar", "  Top panel", "    Clock", "    Sensor Monitor"}),
           "pages move between panels");
    EXPECT(current() == "Clock", "moved page opens");
    window.open_path("panels/panel-2/sensors-1");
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
    window.open_path("panels");
    processFor(50);

    QTreeView *tree = window.findChild<QTreeView *>("settingsCategoryTree");
    const auto pages = [&] { return subtree(tree->model()); };
    const auto current = [&] { return tree->currentIndex().data().toString(); };
    const auto positions = [&] {
        QComboBox *combo = shownControl<QComboBox>(window, "panelPosition");
        return QStringList{combo->currentText(), combo->itemText(0), combo->itemText(1)};
    };
    const auto list = [&](const QString &name = "appletList") { return shownControl<QListWidget>(window, name); };
    const auto panels = [&] {
        QStringList names;
        for (int i = 0; i < list("panelList")->count(); ++i)
            names.append(list("panelList")->item(i)->text());
        return names;
    };
    const auto addButton = [&] { return shownControl<QPushButton>(window, "addPanel"); };
    const auto edges = [&] {
        settings.sync();
        QStringList names;
        for (const panelconfig::PanelEntry &panel : panelconfig::readPanels(settings))
            names.append(settings.value(panel.id + "/position").toString());
        return names;
    };
    if (!addButton() || !list("panelList")) {
        EXPECT(false, "list of panels");
        return;
    }
    const auto noteVisible = [&] {
        QLabel *note = shownControl<QLabel>(window, "settingsNoteLabel");
        return note != nullptr;
    };
    EXPECT(current() == "Panels" && panels() == QStringList{"Bottom panel"} && addButton()->isEnabled()
           && !noteVisible(), "one panel");
    shoot(window, "panels-1");

    addButton()->click();
    processFor(50);
    EXPECT(pages() == QStringList({"Panels", "  Bottom panel", "    Taskbar", "    Clock", "  Top panel"}), "panel added");
    EXPECT(current() == "Top panel" && list() && list()->count() == 0, "new panel opens");
    EXPECT(positions() == QStringList({"Top", "Top", "Bottom (swaps the panels)"}), "occupied edge");
    window.open_path("panels");
    processFor(50);
    EXPECT(panels() == QStringList({"Bottom panel", "Top panel"}) && addButton()->isEnabled()
           && noteVisible(), "two panels");
    addButton()->click();
    processFor(50);
    EXPECT(current() == "Left panel" && shownControl<QComboBox>(window, "panelLength")->itemText(0) == "Full height"
           && shownControl<QComboBox>(window, "panelAlignment")->itemText(0) == "Top"
           && shownControl<QComboBox>(window, "panelAlignment")->itemText(2) == "Bottom", "vertical panel's page");
    shoot(window, "panel-left");
    window.open_path("panels");
    processFor(50);
    addButton()->click();
    processFor(50);
    window.open_path("panels");
    processFor(50);
    EXPECT(panels() == QStringList({"Bottom panel", "Top panel", "Left panel", "Right panel"}) && !addButton()->isEnabled(), "no edge left");
    for (const char *id : {"panel-3", "panel-4"})
        panelconfig::removePanel(settings, id);
    settings.sync();
    window.OpenPage("panels", {});
    processFor(50);
    shoot(window, "panels-2");

    // Reordering panels in Panel Settings updates Panel.conf and the sidebar tree.
    QListWidget *panelList = list("panelList");
    panelList->insertItem(0, panelList->takeItem(1));
    for (QObject *child : panelList->children()) {
        if (qstrcmp(child->metaObject()->className(), "ReorderListener") == 0)
            QMetaObject::invokeMethod(child, "reordered");
    }
    processFor(50);
    settings.sync();
    EXPECT(settings.value("panels").toStringList() == QStringList({"panel-2", "panel-1"}), "panel order saved");
    EXPECT(pages() == QStringList({"Panels", "  Top panel", "  Bottom panel", "    Taskbar", "    Clock"}),
           "sidebar follows panel order");
    window.open_path("panels/panel-1");
    processFor(20);
    window.open_path("panels");
    processFor(50);
    EXPECT(panels() == QStringList({"Top panel", "Bottom panel"}), "panel order persists on reopen");

    // Restore panel-1 first for the swap/remove checks below.
    panelList = list("panelList");
    panelList->insertItem(0, panelList->takeItem(1));
    for (QObject *child : panelList->children()) {
        if (qstrcmp(child->metaObject()->className(), "ReorderListener") == 0)
            QMetaObject::invokeMethod(child, "reordered");
    }
    processFor(50);
    settings.sync();
    EXPECT(settings.value("panels").toStringList() == QStringList({"panel-1", "panel-2"}), "panel order restored");

    QMetaObject::invokeMethod(list("panelList")->itemDelegate(), "gearClicked", Q_ARG(QString, "panel-1"));
    processFor(50);
    EXPECT(current() == "Bottom panel" && positions() == QStringList({"Bottom", "Top (swaps the panels)", "Bottom"}), "opened from the list");
    shoot(window, "panel-page");

    // Alignment has no effect in a full panel with a stretcher.
    const auto value = [&](const char *key) {
        settings.sync();
        return settings.value(QString("panel-1/") + key).toString();
    };
    QComboBox *length = shownControl<QComboBox>(window, "panelLength");
    QComboBox *alignment = shownControl<QComboBox>(window, "panelAlignment");
    const auto explained = [&] {
        for (const QLabel *label : window.findChildren<QLabel *>("settingsRowDescription"))
            if (label->isVisible() && label->text().contains("stretcher"))
                return true;
        return false;
    };
    EXPECT(length && alignment && alignment->isEnabled() && !explained()
           && alignment->currentText() == "Center", "alignment offered");
    if (!length || !alignment)
        return;
    alignment->setCurrentIndex(2);
    processFor(50);
    EXPECT(value("alignment") == "end", "alignment saved");
    QMenu *addMenu = nullptr;
    for (QPushButton *button : window.findChildren<QPushButton *>())
        addMenu = button->isVisible() && button->menu() ? button->menu() : addMenu;
    QMetaObject::invokeMethod(addMenu, "aboutToShow");
    EXPECT(addMenu->actions().constLast()->text() == "Stretcher", "stretcher offered");
    addMenu->actions().constLast()->trigger();
    processFor(50);
    EXPECT(savedIds().contains("stretcher-1") && !alignment->isEnabled() && explained(), "alignment disabled");
    shoot(window, "panel-stretcher");
    length->setCurrentIndex(1);
    processFor(50);
    EXPECT(value("length") == "contents" && alignment->isEnabled() && !explained(), "enabled when it fits its contents");
    length->setCurrentIndex(0);
    QMetaObject::invokeMethod(list()->itemDelegate(), "removeClicked", Q_ARG(int, 2));
    processFor(50);
    EXPECT(!savedIds().contains("stretcher-1") && alignment->isEnabled() && !explained(), "enabled without the stretcher");

    shownControl<QComboBox>(window, "panelPosition")->setCurrentIndex(0);
    processFor(50);
    EXPECT(edges() == QStringList({"Top", "Bottom"}), "swapped");
    EXPECT(positions() == QStringList({"Top", "Top", "Bottom (swaps the panels)"}), "relabelled");
    EXPECT(pages() == QStringList({"Panels", "  Top panel", "    Taskbar", "    Clock", "  Bottom panel"})
           && current() == "Top panel" && tree->isExpanded(tree->currentIndex()), "pages renamed after their edges");

    // Moving an applet, whose page has an edit not saved yet.
    window.open_path("panels/panel-1/clock-1");
    processFor(50);
    QComboBox *format = nullptr;
    for (QComboBox *combo : window.findChildren<QComboBox *>())
        format = combo->isVisible() ? combo : format;
    window.open_path("panels/panel-1");
    processFor(50);
    format->setCurrentIndex(0);
    QMetaObject::invokeMethod(list()->itemDelegate(), "moveClicked", Q_ARG(QString, "clock-1"), Q_ARG(QPoint, QPoint(10, 10)));
    QMenu *menu = nullptr;
    for (QMenu *candidate : window.findChildren<QMenu *>("moveAppletMenu"))
        menu = candidate->isVisible() ? candidate : menu;
    EXPECT(menu && menu->actions().size() == 1 && menu->actions().first()->text() == "Move to Bottom panel", "other panels offered");
    if (!menu)
        return;
    menu->actions().first()->trigger();
    menu->close();
    processFor(50);
    EXPECT(pages() == QStringList({"Panels", "  Top panel", "    Taskbar", "  Bottom panel", "    Clock"}), "page moved");
    EXPECT(savedIds() == QStringList({"taskbar-1", "clock-1"}) && list()->count() == 1 && current() == "Top panel", "applet moved");
    EXPECT(stored("clock-1", "12hour").toString() == "false", "settings and pending edit kept");

    window.open_path("panels");
    processFor(50);
    QMetaObject::invokeMethod(list("panelList")->itemDelegate(), "removeClicked", Q_ARG(int, 1));
    QMessageBox *box = window.findChild<QMessageBox *>();
    EXPECT(box && box->text().contains("the bottom panel"), "asks first");
    if (!box)
        return;
    box->accept();
    processFor(600);
    EXPECT(pages() == QStringList({"Panels", "  Top panel", "    Taskbar"}) && current() == "Panels"
           && panels() == QStringList{"Top panel"} && addButton()->isEnabled() && !noteVisible(), "panel removed");
    EXPECT(savedIds() == QStringList{"taskbar-1"} && !QFile::exists(panelconfig::instanceFile("clock-1")), "applets and settings removed");
    settings.sync();
    EXPECT(!settings.childGroups().contains("panel-2"), "no leftovers");

    // An applet's page whose panel disappears.
    panelconfig::addPanel(settings);
    panelconfig::writeApplets(settings, "panel-2", {{"clock", "clock-1"}});
    settings.sync();
    window.OpenPage("panels/panel-2/clock-1", {});
    EXPECT(current() == "Clock", "hand-added panel");
    panelconfig::removePanel(settings, "panel-2");
    settings.sync();
    window.OpenPage("panels/panel-2/clock-1", {});
    EXPECT(pages() == QStringList({"Panels", "  Top panel", "    Taskbar"}), "pages gone with their panel");
}

void testPanelSizeControls()
{
    QSettings forestSettings("Forest", "Forest");
    forestSettings.clear();
    forestSettings.sync();

    QSettings settings("Forest", "Panel");
    settings.clear();
    panelconfig::writeApplets(settings, "panel-1", {{"clock", "clock-1"}});
    settings.sync();

    SettingsManager window;
    window.load_settings_ui();
    window.resize(1000, 800);
    window.show();
    window.open_path("panels/panel-1");
    processFor(50);

    auto *useGlobal = shownControl<QCheckBox>(window, "panelUseGlobalSize");
    auto *autoText = shownControl<QCheckBox>(window, "panelAutoTextSize");
    EXPECT(useGlobal && autoText, "size checkboxes present");
    if (!useGlobal || !autoText)
        return;

    EXPECT(useGlobal->isChecked() && autoText->isChecked(), "defaults use global size and automatic text size");
    EXPECT(!shownControl<QWidget>(window, "panelSizeControl") && !shownControl<QWidget>(window, "panelTextSizeControl"),
           "sliders hidden by default");

    useGlobal->setChecked(false);
    processFor(50);
    auto *sizeSlider = shownControl<QSlider>(window, "panelSizeSlider");
    auto *sizeLabel = shownControl<QLabel>(window, "panelSizeValue");
    EXPECT(sizeSlider && sizeLabel && sizeSlider->value() == 100 && sizeLabel->text() == "100%",
           "unchecking global size reveals slider at global default");
    settings.sync();
    EXPECT(settings.value("panel-1/size").toInt() == 100 && !settings.contains("panel-1/text_size"),
           "panel size written, text_size stays automatic");

    sizeSlider->setValue(150);
    processFor(50);
    settings.sync();
    EXPECT(sizeLabel->text() == "150%" && settings.value("panel-1/size").toInt() == 150
           && !settings.contains("panel-1/text_size"), "size slider saves 150%");

    // Unchecking automatic text size initializes to the panel's current size (150%), no jump.
    autoText->setChecked(false);
    processFor(50);
    auto *textSlider = shownControl<QSlider>(window, "panelTextSizeSlider");
    auto *textLabel = shownControl<QLabel>(window, "panelTextSizeValue");
    EXPECT(textSlider && textLabel && textSlider->value() == 150 && textLabel->text() == "150%",
           "text size slider starts at current panel size");
    textSlider->setValue(120);
    processFor(50);
    settings.sync();
    EXPECT(textLabel->text() == "120%" && settings.value("panel-1/text_size").toInt() == 120,
           "text size slider saves 120%");

    // Checking both back removes the overrides from Panel.conf.
    autoText->setChecked(true);
    useGlobal->setChecked(true);
    processFor(50);
    settings.sync();
    EXPECT(!settings.contains("panel-1/size") && !settings.contains("panel-1/text_size"),
           "re-enabling global/auto removes keys");
    EXPECT(!shownControl<QWidget>(window, "panelSizeControl") && !shownControl<QWidget>(window, "panelTextSizeControl"),
           "sliders hidden again");

    // Reopening loads pre-existing values.
    settings.setValue("panel-1/size", 175);
    settings.setValue("panel-1/text_size", 110);
    settings.sync();
    window.open_path("panels");
    processFor(20);
    window.open_path("panels/panel-1");
    processFor(50);
    EXPECT(!useGlobal->isChecked() && !autoText->isChecked()
           && shownControl<QSlider>(window, "panelSizeSlider")->value() == 175
           && shownControl<QSlider>(window, "panelTextSizeSlider")->value() == 110,
           "reopening loads saved panel sizes");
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
    EXPECT(names({{"panel-1", clocks, Qt::BottomEdge}})
               == QStringList({"panels=Panels", "panels/panel-1=Bottom panel", "panels/panel-1/clock-1=Clock 1",
                               "panels/panel-1/clock-3=Clock 2"}), "one panel");
    EXPECT(names({{"panel-3", clocks, Qt::BottomEdge}, {"panel-1", {{"clock", "clock-2"}}, Qt::TopEdge}})
               == QStringList({"panels=Panels", "panels/panel-3=Bottom panel", "panels/panel-3/clock-1=Clock 1 – Bottom panel",
                               "panels/panel-3/clock-3=Clock 2 – Bottom panel", "panels/panel-1=Top panel",
                               "panels/panel-1/clock-2=Clock – Top panel"}), "several panels");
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
    testPanelSizeControls();
    return foresttest::finish("panel_settings_test");
}
