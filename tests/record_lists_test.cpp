// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"

#include "hotkeyconfig.h"
#include "panel/panel-library/panelconfig.h"
#include "panel/panel-plugins/quicklaunch/quicklaunchconfig.h"
#include "sessionconfig.h"

#include <QSettings>
#include <QTemporaryDir>

namespace {

void testHotkeys()
{
    QTemporaryDir dir;
    EXPECT(dir.isValid(), "temp dir valid");
    const QString path = dir.filePath("Forest.conf");

    QSettings s(path, QSettings::IniFormat);
    EXPECT(hotkeyconfig::readHotkeys(s).isEmpty(), "missing hotkeys reads empty");

    HotkeyEntry e1;
    e1.description = QStringLiteral("Terminal");
    e1.trigger = QStringLiteral("LOGO+q");
    e1.action = QStringLiteral("qterminal");

    HotkeyEntry e2;
    e2.description = QStringLiteral("Volume Up");
    e2.trigger = QStringLiteral("xf86audioraisevolume");
    e2.action = QStringLiteral("volup");
    e2.repeat = true;
    e2.repeatInterval = 150;
    e2.allowOnLockscreen = true;

    hotkeyconfig::writeHotkeys(s, {e1, e2});
    s.sync();
    EXPECT(s.value("hotkeys/size").toInt() == 2, "hotkeys written with size=2");

    QSettings s2(path, QSettings::IniFormat);
    const QList<HotkeyEntry> loaded = hotkeyconfig::readHotkeys(s2);
    EXPECT(loaded.size() == 2, "hotkeys round-trip count");
    EXPECT(loaded[0].id == "1" && loaded[0].description == "Terminal" && loaded[0].trigger == "LOGO+q"
           && loaded[0].action == "qterminal" && !loaded[0].repeat && !loaded[0].allowOnLockscreen,
           "hotkey 0 round-trip");
    EXPECT(loaded[1].id == "2" && loaded[1].repeat && loaded[1].repeatInterval == 150
           && loaded[1].allowOnLockscreen, "hotkey 1 round-trip");

    // Shrinking removes stale tail entries, and writing empty preserves size=0.
    hotkeyconfig::writeHotkeys(s2, {e1});
    s2.sync();
    EXPECT(!s2.contains("hotkeys/2/action"), "shrunk hotkey tail removed");
    EXPECT(hotkeyconfig::readHotkeys(s2).size() == 1, "shrunk hotkeys count");

    hotkeyconfig::writeHotkeys(s2, {});
    s2.sync();
    EXPECT(s2.contains("hotkeys/size") && s2.value("hotkeys/size").toInt() == 0, "empty hotkeys size=0");
    EXPECT(hotkeyconfig::readHotkeys(s2).isEmpty(), "empty hotkeys reads empty");
}

void testAutostart()
{
    QTemporaryDir dir;
    EXPECT(dir.isValid(), "temp dir valid");
    const QString path = dir.filePath("Session.conf");

    QSettings s(path, QSettings::IniFormat);
    EXPECT(sessionconfig::readAutostartCommands(s).isEmpty(), "missing autostart reads empty");

    const QStringList cmds = {QStringLiteral("nm-applet"), QStringLiteral("blueman-applet --tray")};
    sessionconfig::writeAutostartCommands(s, cmds);
    s.sync();
    EXPECT(s.value("Autostart/size").toInt() == 2, "autostart written with size=2");

    QSettings s2(path, QSettings::IniFormat);
    EXPECT(sessionconfig::readAutostartCommands(s2) == cmds, "autostart round-trip");

    sessionconfig::writeAutostartCommands(s2, {cmds[0]});
    s2.sync();
    EXPECT(!s2.contains("Autostart/2/command"), "shrunk autostart tail removed");
    EXPECT(sessionconfig::readAutostartCommands(s2) == QStringList({cmds[0]}), "shrunk autostart count");

    sessionconfig::writeAutostartCommands(s2, {});
    s2.sync();
    EXPECT(sessionconfig::readAutostartCommands(s2).isEmpty(), "empty autostart reads empty");
}

void testQuicklaunch()
{
    QTemporaryDir dir;
    EXPECT(dir.isValid(), "temp dir valid");
    const QString path = dir.filePath("Quicklaunch.conf");

    QSettings s(path, QSettings::IniFormat);
    EXPECT(quicklaunchconfig::readLaunchers(s).isEmpty(), "missing quicklaunch reads empty");

    const QStringList paths = {
        QStringLiteral("/usr/share/applications/a.desktop"),
        QStringLiteral("/usr/share/applications/b.desktop"),
    };
    quicklaunchconfig::writeLaunchers(s, paths);
    s.sync();
    EXPECT(s.value("launchers/size").toInt() == 2, "quicklaunch written with size=2");

    QSettings s2(path, QSettings::IniFormat);
    EXPECT(quicklaunchconfig::readLaunchers(s2) == paths, "quicklaunch round-trip");

    quicklaunchconfig::writeLaunchers(s2, {});
    s2.sync();
    EXPECT(quicklaunchconfig::readLaunchers(s2).isEmpty(), "empty quicklaunch reads empty");
}

void testPanels()
{
    using panelconfig::PanelEntry;
    QTemporaryDir dir;
    EXPECT(dir.isValid(), "temp dir valid");
    const QString path = dir.filePath("Panel.conf");
    const auto ids = [](const PanelEntry &panel) {
        QStringList list;
        for (const panelconfig::PluginEntry &entry : panel.applets)
            list.append(entry.name + "=" + entry.id);
        return list;
    };

    {
        QSettings s(path, QSettings::IniFormat);
        const QList<PanelEntry> none = panelconfig::readPanels(s);
        EXPECT(none.size() == 1 && none[0].id == "panel-1" && none[0].applets.isEmpty(), "missing config is one empty panel");
        panelconfig::writeApplets(s, "panel-1", {{"mainmenu", "mainmenu-1"}, {"clock", "clock-2"}});
        s.setValue("panel-1/position", "Top");
        panelconfig::writeApplets(s, "panel-1", {{"clock", "clock-2"}});
        panelconfig::writeApplets(s, "panel-4", {{"clock", "clock-1"}});
    }
    {
        QSettings s(path, QSettings::IniFormat);
        const QList<PanelEntry> panels = panelconfig::readPanels(s);
        EXPECT(panels.size() == 2 && panels[0].id == "panel-1" && panels[1].id == "panel-4"
               && ids(panels[0]) == QStringList{"clock=clock-2"} && ids(panels[1]) == QStringList{"clock=clock-1"},
               "round trip");
        EXPECT(s.value("panel-1/position") == "Top" && !s.contains("panel-1/applets/2/name"), "only the applets replaced");
        EXPECT(panelconfig::allApplets(panels).size() == 2, "applets of all panels");
    }

    // Hand-edited: bad and repeated panel IDs, and missing, repeated and unsafe applet IDs.
    const QString broken = dir.filePath("broken.conf");
    {
        QFile f(broken);
        EXPECT(f.open(QIODevice::WriteOnly), "write broken config");
        f.write("[General]\npanels=a, ../b, a, c\n\n"
                "[a]\napplets\\1\\name=clock\napplets\\2\\name=clock\napplets\\2\\id=clock-1\n"
                "applets\\3\\id=nameless\napplets\\size=3\n\n"
                "[c]\napplets\\1\\name=clock\napplets\\1\\id=clock-1\n"
                "applets\\2\\name=clock\napplets\\2\\id=../../x\napplets\\size=2\n");
    }
    QSettings s(broken, QSettings::IniFormat);
    const QList<PanelEntry> panels = panelconfig::readPanels(s);
    EXPECT(panels.size() == 2 && panels[0].id == "a" && panels[1].id == "c", "bad panel IDs dropped");
    EXPECT(ids(panels[0]) == QStringList({"clock=clock-2", "clock=clock-1"})
           && ids(panels[1]) == QStringList({"clock=clock-3", "clock=clock-4"}),
           "applet IDs unique across panels, valid ones kept");
}

void testPanelEdges()
{
    QTemporaryDir dir;
    QSettings s(dir.filePath("Panel.conf"), QSettings::IniFormat);
    const auto edges = [&s] {
        QStringList list;
        for (const panelconfig::PanelEntry &panel : panelconfig::readPanels(s))
            list.append(panel.id + "=" + (panel.edge ? panelconfig::positionFromEdge(*panel.edge) : "none"));
        return list;
    };
    EXPECT(edges() == QStringList{"panel-1=Bottom"}, "default edge");

    // Adding from an empty config keeps the default panel.
    s.setValue("panel-2/autohide", true);
    EXPECT(panelconfig::addPanel(s) == "panel-2" && edges() == QStringList({"panel-1=Bottom", "panel-2=Top"})
           && !s.contains("panel-2/autohide"), "added on the free edge, without leftovers");
    panelconfig::addPanel(s);
    panelconfig::addPanel(s);
    EXPECT(edges().mid(2) == QStringList({"panel-3=Left", "panel-4=Right"}), "then the sides");
    EXPECT(panelconfig::addPanel(s).isEmpty() && edges().size() == 4, "no free edge");
    panelconfig::removePanel(s, "panel-4");
    panelconfig::removePanel(s, "panel-3");

    panelconfig::moveToEdge(s, "panel-1", Qt::TopEdge);
    EXPECT(edges() == QStringList({"panel-1=Top", "panel-2=Bottom"}), "swapped");

    // Conflicts: valid positions win over moved panels, whatever the order.
    s.setValue("panels", QStringList{"l", "r", "a", "b", "c"});
    s.setValue("l/position", "Left");
    s.setValue("r/position", "Right");
    s.setValue("a/position", "Bottom");
    s.setValue("b/position", "Bottom");
    s.setValue("c/position", "Top");
    EXPECT(edges() == QStringList({"l=Left", "r=Right", "a=Bottom", "b=none", "c=Top"}), "no edge left");
    panelconfig::moveToEdge(s, "b", Qt::TopEdge);
    EXPECT(edges() == QStringList({"l=Left", "r=Right", "a=Bottom", "b=none", "c=Top"}), "nothing to swap");
    panelconfig::removePanel(s, "l");
    EXPECT(edges() == QStringList({"r=Right", "a=Bottom", "b=Left", "c=Top"}), "conflicting panel on a side");
    s.setValue("panels", QStringList{"a", "b", "c"});
    s.setValue("b/position", "Left");
    panelconfig::moveToEdge(s, "a", Qt::LeftEdge);
    EXPECT(edges() == QStringList({"a=Left", "b=Bottom", "c=Top"}), "swapped with a side");
    s.setValue("a/position", "Bottom");
    s.setValue("b/position", "Top");
    s.setValue("c/position", "Top");
    panelconfig::removePanel(s, "c");
    EXPECT(edges() == QStringList({"a=Bottom", "b=Top"}) && !s.contains("c/position"), "freed by removing a panel");
    panelconfig::moveToEdge(s, "b", Qt::BottomEdge);
    EXPECT(edges() == QStringList({"a=Top", "b=Bottom"}), "swapped from where it was shown");

    panelconfig::removePanel(s, "a");
    panelconfig::removePanel(s, "b");
    EXPECT(edges() == QStringList{"b=Bottom"}, "last panel kept");
}

void testNewInstanceId()
{
    QTemporaryDir dir;
    qputenv("XDG_CONFIG_HOME", dir.path().toUtf8());
    QSettings("Forest", panelconfig::instanceSettings("clock-2")).setValue("12hour", true);
    EXPECT(panelconfig::instanceFile("clock-2") == dir.filePath("Forest/panel/clock-2.conf")
           && QFile::exists(panelconfig::instanceFile("clock-2")), "instance file location");
    EXPECT(panelconfig::makeNewInstanceId("clock", {"clock-1"}) == "clock-3", "IDs with leftover settings skipped");
}

} // namespace

int main()
{
    testHotkeys();
    testAutostart();
    testQuicklaunch();
    testPanels();
    testPanelEdges();
    testNewInstanceId();
    return foresttest::finish("record_lists_test");
}
