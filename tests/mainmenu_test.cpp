// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"

#include "appindex.h"
#include "appusage.h"
#include "library/fstyleloader/fstyleloader.h"
#include "panel/panel-library/panelconfig.h"
#include "panel/panel-library/panelpluginterface.h"
#include "panel/panel-plugins/mainmenu/calculator.h"
#include "panel/panel-plugins/mainmenu/menulist.h"
#include "panel/panel-plugins/mainmenu/menumodel.h"
#include "panel/panel-plugins/mainmenu/menusearch.h"
#include "panel/panel-plugins/mainmenu/searchmatch.h"
#include "panel/panel-plugins/taskbar/taskbarconfig.h"
#include "pluginloader.h"

#include <QAbstractItemModelTester>
#include <QApplication>
#include <QClipboard>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMouseEvent>
#include <QTemporaryDir>

#include <memory>

using namespace searchmatch;

namespace {

Tier tierOf(const Target &target, const QString &query)
{
    return match(target, Query(query));
}

void testMatching()
{
    const Target code("Visual Studio Code", "code", {"Text Editor", "vscode"}, "Edit and refactor");
    EXPECT(tierOf(code, "visual studio code") == ExactName, "exact name");
    EXPECT(tierOf(code, "Visual St") == NamePrefix, "name prefix");
    EXPECT(tierOf(code, "stud") == NameWordPrefix, "word prefix");
    EXPECT(tierOf(code, "vsc") == Initials, "initials");
    EXPECT(tierOf(code, "udio") == Substring, "substring");
    EXPECT(tierOf(code, "editor") == TermPrefix, "generic name word");
    EXPECT(tierOf(code, "refac") == CommentPrefix, "comment word");
    EXPECT(tierOf(code, "zzz") == NoMatch, "no match");
    EXPECT(tierOf(code, "") == NoMatch && tierOf(code, "  ") == NoMatch, "empty query");
    EXPECT(tierOf(code, "code visual") == NameWordPrefix, "words in any order");
    EXPECT(tierOf(code, "code zzz") == NoMatch, "every word has to match");
    EXPECT(tierOf(Target("Files", "nautilus"), "naut") == CommandPrefix, "command prefix");
    EXPECT(tierOf(Target("Files", "nautilus"), "til") == Substring, "command substring");
    EXPECT(tierOf(Target("Files", "nautilus"), "ut") == NoMatch, "short substrings ignored");

    EXPECT(tierOf(Target("LibreOffice Writer", ""), "office") == NameWordPrefix, "camelCase word");
    EXPECT(tierOf(Target("Qt LibreOffice", ""), "libreo") == NameWordPrefix, "prefix across a camelCase break");
    EXPECT(tierOf(Target("KeePassXC", ""), "xc") == NameWordPrefix, "capitals after a word");
    EXPECT(tierOf(Target("QTerminal", ""), "term") == NameWordPrefix, "leading capital split off");
    EXPECT(tierOf(Target("GNU Image Manipulation Program", ""), "gimp") == Initials, "GIMP initials");

    EXPECT(tierOf(Target(QStringLiteral("Éditeur de texte"), ""), "editeur") == NamePrefix, "accents optional");
    EXPECT(tierOf(Target("Editeur", ""), QStringLiteral("ÉDIT")) == NamePrefix, "accents typed needlessly");
    EXPECT(tierOf(Target(QStringLiteral("E\u0301diteur"), ""), "edit") == NamePrefix, "decomposed name");
    EXPECT(tierOf(Target(QStringLiteral("Калькулятор"), ""), QStringLiteral("кальк")) == NamePrefix, "Cyrillic");

    const Target firefox("Firefox", "");
    for (const char *typo : {"firfox", "fierfox", "firrefox", "farefox", "frefox"})
        EXPECT(tierOf(firefox, typo) == Typo, typo);
    EXPECT(tierOf(firefox, "firefoxx") == Typo, "extra trailing character");
    EXPECT(tierOf(firefox, "fxrefxx") == NoMatch, "two edits");
    EXPECT(tierOf(firefox, "frf") == Subsequence, "subsequence");
    EXPECT(tierOf(firefox, "rfx") == NoMatch, "subsequence must begin at a word start");
    EXPECT(tierOf(Target("abxxxxxc", ""), "abc") == NoMatch, "subsequence gap limit");
    EXPECT(tierOf(Target("abxxbxxc", ""), "abc") == Subsequence, "later match within the gap limit");
}

void testCalculator()
{
    const auto value = [](const QString &text) {
        const auto result = calculator::evaluate(text);
        return result ? calculator::format(*result) : QString();
    };
    EXPECT(value("1+2*3") == "7" && value("(1+2)*3") == "9", "precedence");
    EXPECT(value("10-3-2") == "5" && value("2^3^2") == "512", "associativity");
    EXPECT(value("-2^2") == "-4" && value("2^-1") == "0.5" && value("2*-3") == "-6", "signs");
    EXPECT(value("0.1+0.2") == "0.3" && value(".5*4") == "2", "decimals");
    EXPECT(value(" = 7 % 4 ") == "3", "leading equals, spaces");
    EXPECT(value(QStringLiteral("6×7÷2−1")) == "20", "typographic operators");
    EXPECT(value("0*-1") == "0", "no negative zero");
    for (const char *text : {"", "=", "42", "-5", "(5)", "1+", "+", "1/0", "0/0", "1.2.3+1", "2 3", "(1+2", "1+2)",
                             "7-zip", "c++", ".", "1+.", "1^x", "9^9^9^9"})
        EXPECT(value(text).isEmpty(), text);
    EXPECT(!calculator::evaluate(QString(100000, '(')), "length limit");
    EXPECT(calculator::format(*calculator::evaluate("1,5+1", ','), ',') == "2,5", "decimal comma");
    EXPECT(!calculator::evaluate("1,5+1"), "comma rejected elsewhere");
}

QList<MenuEntry> entriesFor(const QStringList &keys)
{
    QList<MenuEntry> entries;
    for (const QString &key : keys)
        entries.append({MenuEntry::App, key, key.toUpper(), {}, {}, {}, {}});
    return entries;
}

void testModelDiffs()
{
    MenuModel model;
    QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::Fatal);
    int resets = 0;
    int changes = 0;
    QObject::connect(&model, &QAbstractItemModel::modelReset, [&] { ++resets; });
    QObject::connect(&model, &QAbstractItemModel::dataChanged, [&] { ++changes; });

    const auto set = [&](const QStringList &keys) {
        model.setEntries(entriesFor(keys));
        QStringList shown;
        for (int i = 0; i < model.rowCount(); ++i)
            shown.append(model.entry(i)->key);
        EXPECT(shown == keys, qPrintable("rows after update: " + keys.join(' ')));
    };
    for (const char *keys : {"a b c d", "b d", "d b", "x d y b", "b y d x", "", "a", "c b a", "a b c"})
        set(QString(keys).split(' ', Qt::SkipEmptyParts));
    EXPECT(resets == 0 && changes == 0, "small differences update in place");

    QList<MenuEntry> renamed = entriesFor({"a", "b", "c"});
    renamed[1].detail = "new";
    model.setEntries(renamed);
    EXPECT(changes == 1 && model.entry(1)->detail == "new", "changed row updated");

    QStringList many;
    for (int i = 0; i < 100; ++i)
        many.append(QString::number(i));
    set(many);
    EXPECT(resets == 1, "large difference resets");
}

void writeApp(const QString &path, const QByteArray &name, const QByteArray &extra = {})
{
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    EXPECT(file.open(QIODevice::WriteOnly), "desktop file writable");
    file.write("[Desktop Entry]\nType=Application\nExec=true\nName=" + name + '\n' + extra);
}

QStringList textsOf(const QList<MenuEntry> &entries)
{
    QStringList texts;
    for (const MenuEntry &entry : entries)
        texts.append(entry.text);
    return texts;
}

void testSearch()
{
    QTemporaryDir tmp;
    writeApp(tmp.filePath("apps/disks.desktop"), "Disks", "Keywords=drive;partition;\n");
    writeApp(tmp.filePath("apps/display-test.desktop"), "Display Test");
    writeApp(tmp.filePath("apps/discord.desktop"), "Discord");
    AppIndex index({tmp.filePath("apps")});
    AppUsage usage(tmp.filePath("usage"));

    MenuSearch search(&index, &usage, nullptr);
    search.setApps(index.apps());
    search.setSettingsPages({{"displays/displays", "Display Configuration", "", 0, {"monitor"}},
                             {"notifications/notifications", "Notifications", "", 0, {}}});

    EXPECT(textsOf(search.search("dis")) == QStringList({"Discord", "Disks", "Display Test", "Display Configuration"}),
           "by name, apps before settings");
    usage.recordLaunch("display-test.desktop");
    EXPECT(textsOf(search.search("dis")).first() == "Display Test", "used apps first");
    EXPECT(textsOf(search.search("disk")).first() == "Disks", "better match beats usage");
    EXPECT(textsOf(search.search("partition")) == QStringList{"Disks"}, "keywords searched");

    const QList<MenuEntry> monitor = search.search("monitor");
    EXPECT(monitor.size() == 1 && monitor[0].kind == MenuEntry::SettingsPage
               && monitor[0].key == "settings:displays/displays", "settings page by keyword");
    EXPECT(search.search("notif").value(0).detail == "Settings", "category not repeated");
    const QList<MenuEntry> sum = search.search("2+3");
    EXPECT(sum.size() == 1 && sum[0].kind == MenuEntry::Calculation && sum[0].text == "5", "calculator result");
    EXPECT(search.search("zzzz").isEmpty(), "nothing found");
}

void press(QWidget *target, int key, const QString &text = {})
{
    QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier, text);
    QApplication::sendEvent(target, &down);
}

void processFor(int ms)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 10);
}

// The source tree's theme, not the installed one.
void applyRepoTheme(const QString &theme)
{
    const QString dir = QStringLiteral(TEST_THEMES_DIR);
    const QStringList chain = foresttheme::chain(dir, theme);
    QApplication::setStyle(new ForestOutlineStyle);
    QApplication::setPalette(foresttheme::palette(dir, chain, QApplication::style()->standardPalette()));
    qApp->setStyleSheet(foresttheme::stylesheet(dir, chain, {"forest", "shared"}));
}

// Drives the real applet. MAINMENU_SCREENSHOT_DIR saves what it looks like.
void testApplet(const QString &root)
{
    // Installed settings pages are searched too, so "Gyzmo" must not match any of their keywords.
    for (const char *name : {"Alpha", "Beta", "Gyzmo"})
        writeApp(root + "/data/applications/" + QByteArray(name).toLower() + ".desktop", name, "Categories=Utility;\n");
    writeApp(root + "/data/applications/draw.desktop", "Draw", "Categories=Graphics;\n");
    writeApp(root + "/data/applications/draw-flatpak.desktop", "Draw", "Categories=Graphics;\nX-Flatpak=org.Draw\n");

    QString error;
    auto *factory = pluginloader::load<PanelAppletFactory>(QStringLiteral(TEST_MAINMENU_APPLET_PATH),
                                                           QLatin1String(FOREST_PANEL_APPLET_FACTORY_IID), &error);
    EXPECT(factory, qPrintable("applet loads: " + error));
    if (!factory)
        return;

    AppIndex index;
    QWidget panel;
    PanelAppletContext context;
    context.appIndex = &index;
    std::unique_ptr<PanelApplet> applet(factory->create(context, &panel));
    panel.show();

    // Classes are per module, so find the menu's widgets by name.
    const auto showMenu = [&] { QMetaObject::invokeMethod(dynamic_cast<QObject *>(factory), "showmenu", Q_ARG(QString, "")); };
    showMenu();
    processFor(150); // closing is blocked for the first 100 ms
    QWidget *menu = nullptr;
    for (QWidget *widget : QApplication::topLevelWidgets())
        if (widget->objectName() == "mainMenuPopup") menu = widget;
    EXPECT(menu && menu->isVisible(), "menu shown");
    if (!menu)
        return;
    auto *searchBox = menu->findChild<QLineEdit *>("mainMenuSearch");
    auto *results = menu->findChild<QListView *>("mainMenuList");
    const auto left = menu->findChildren<QListView *>("mainMenuCategories");
    EXPECT(searchBox && results && left.size() == 2, "menu widgets found");
    if (!searchBox || !results || left.size() != 2)
        return;
    QListView *categories = left[0]->model()->rowCount() > 1 ? left[0] : left[1];

    const auto highlighted = [](QListView *list) { return static_cast<MenuList *>(list)->highlightedRow(); };
    const auto shown = [&] {
        QStringList texts;
        for (int i = 0; i < results->model()->rowCount(); ++i)
            texts.append(results->model()->index(i, 0).data().toString());
        return texts;
    };
    const auto shoot = [&](const char *name) {
        const QString dir = qEnvironmentVariable("MAINMENU_SCREENSHOT_DIR");
        if (!dir.isEmpty())
            menu->grab().save(dir + '/' + name + ".png");
    };

    EXPECT(shown() == QStringList({"Alpha", "Beta", "Draw", "Draw", "Gyzmo"}), "everything listed");
    EXPECT(highlighted(results) == -1 && highlighted(categories) == -1, "nothing highlighted at first");
    press(searchBox, Qt::Key_Down);
    EXPECT(highlighted(categories) == 0, "Down starts in the categories");
    press(searchBox, Qt::Key_Right);
    EXPECT(shown() == QStringList({"Draw", "Draw"}) && highlighted(results) == 0, "Right opens a category");
    press(searchBox, Qt::Key_Up);
    EXPECT(highlighted(results) == 1, "Up wraps");
    shoot("category");
    press(searchBox, Qt::Key_Left);
    EXPECT(highlighted(categories) == 0 && highlighted(results) == -1, "Left goes back");

    for (const QChar c : QStringLiteral("gy"))
        press(searchBox, c.toUpper().unicode(), c);
    EXPECT(searchBox->text() == "gy" && shown() == QStringList{"Gyzmo"} && highlighted(results) == 0, "typing searches");
    press(searchBox, Qt::Key_Left);
    EXPECT(searchBox->cursorPosition() == 1, "Left moves the text cursor while searching");
    searchBox->setText("dr");
    shoot("search");
    press(searchBox, Qt::Key_Down);
    const int row = highlighted(results);
    EXPECT(row == 1, "Down moves through results");
    QInputMethodEvent composing(QStringLiteral("´"), {});
    QApplication::sendEvent(searchBox, &composing);
    press(searchBox, Qt::Key_Down);
    press(searchBox, Qt::Key_Escape);
    EXPECT(highlighted(results) == row && menu->isVisible(), "navigation keys left to a composing input method");
    QInputMethodEvent committed;
    committed.setCommitString("");
    QApplication::sendEvent(searchBox, &committed);
    press(searchBox, Qt::Key_Down);
    EXPECT(highlighted(results) != row, "navigation works again afterwards");

    // A pointer resting on a row doesn't steal the highlight until it moves.
    const auto move = [&](const QPoint &pos) {
        QMouseEvent event(QEvent::MouseMove, pos, results->viewport()->mapToGlobal(pos), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(results->viewport(), &event);
    };
    searchBox->setText("");
    const QPoint inside = results->visualRect(results->model()->index(2, 0)).center();
    move(inside);
    EXPECT(highlighted(results) == -1, "resting pointer ignored");
    move(inside + QPoint(1, 0));
    EXPECT(highlighted(results) == 2, "moving pointer highlights");

    const auto pins = [] {
        QSettings settings("Forest", "Taskbar");
        return taskbarconfig::readPins(settings);
    };
    const auto rowMenu = [&](QListView *list, int row) {
        const QPoint pos = list->visualRect(list->model()->index(row, 0)).center();
        for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent event(type, pos, list->viewport()->mapToGlobal(pos), Qt::RightButton,
                              type == QEvent::MouseButtonPress ? Qt::RightButton : Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(list->viewport(), &event);
        }
        return qobject_cast<QMenu *>(QApplication::activePopupWidget());
    };
    const auto pinAction = [&](QListView *list, int row) {
        QMenu *menu = rowMenu(list, row);
        for (QAction *action : menu ? menu->actions() : QList<QAction *>()) {
            menu->close();
            if (action->isVisible() && action->text().endsWith("taskbar"))
                return action;
        }
        return static_cast<QAction *>(nullptr);
    };
    EXPECT(rowMenu(results, 0) && !pinAction(results, 0), "no pinning without a taskbar");
    QSettings panelSettings("Forest", "Panel");
    panelconfig::writeApplets(panelSettings, "panel-1", {{"taskbar", "taskbar-1"}});
    QAction *pin = pinAction(results, 0);
    EXPECT(pin && pin->text() == "Pin to taskbar", "pin offered");
    if (pin) {
        pin->trigger();
        EXPECT(pins() == QStringList{"alpha.desktop"}, "pinned by desktop ID");
        pin = pinAction(results, 0);
        EXPECT(pin && pin->text() == "Unpin from taskbar", "unpin offered");
        pinAction(results, 1)->trigger();
        pinAction(results, 0)->trigger();
        EXPECT(pins() == QStringList{"beta.desktop"}, "unpinned, others kept");
    }

    searchBox->setText("6*7");
    shoot("calculator");
    press(searchBox, Qt::Key_Return);
    EXPECT(QGuiApplication::clipboard()->text() == "42" && !menu->isVisible(), "Enter copies the result and closes");
    showMenu();
    EXPECT(searchBox->text().isEmpty() && highlighted(results) == -1, "menu starts fresh");
    shoot("open");
    processFor(150);
    press(searchBox, Qt::Key_Escape);
    EXPECT(!menu->isVisible(), "Escape closes");
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir root;
    // Off the real session bus; QtDBus also hangs unloading a plugin it registered once the app is gone.
    qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:");
    qputenv("XDG_CONFIG_HOME", root.filePath("config").toUtf8());
    qputenv("XDG_STATE_HOME", root.filePath("state").toUtf8());
    if (!qEnvironmentVariableIsSet("MAINMENU_SCREENSHOT_DIR"))
        qputenv("XDG_DATA_DIRS", root.filePath("none").toUtf8());
    qputenv("XDG_DATA_HOME", root.filePath("data").toUtf8());

    QApplication app(argc, argv);
    if (qEnvironmentVariableIsSet("MAINMENU_SCREENSHOT_DIR"))
        applyRepoTheme(qEnvironmentVariable("MAINMENU_SCREENSHOT_THEME", "Round-Dark"));
    testMatching();
    testCalculator();
    testModelDiffs();
    testSearch();
    testApplet(root.path());
    return foresttest::finish("mainmenu");
}
