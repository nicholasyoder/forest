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

void testPanelPlugins()
{
    QTemporaryDir dir;
    EXPECT(dir.isValid(), "temp dir valid");
    const QString path = dir.filePath("Panel.conf");

    QSettings s(path, QSettings::IniFormat);
    EXPECT(panelconfig::readPlugins(s).isEmpty(), "missing panel plugins reads empty");

    const QList<panelconfig::PluginEntry> items = {
        {QStringLiteral("mainmenu"), QStringLiteral("mainmenu-1")},
        {QStringLiteral("separator"), QStringLiteral("separator-1")},
        {QStringLiteral("clock"), QString()},
        {QStringLiteral("clock"), QStringLiteral("clock-1")}, // duplicate id auto-deduped
    };
    panelconfig::writePlugins(s, items);
    s.sync();
    EXPECT(s.value("plugins/size").toInt() == 4, "panel plugins written with size=4");

    QSettings s2(path, QSettings::IniFormat);
    const QList<panelconfig::PluginEntry> loaded = panelconfig::readPlugins(s2);
    EXPECT(loaded.size() == 4
           && loaded[0].name == "mainmenu" && loaded[0].id == "mainmenu-1"
           && loaded[1].name == "separator" && loaded[1].id == "separator-1"
           && loaded[2].name == "clock" && loaded[2].id == "clock-1"
           && loaded[3].name == "clock" && loaded[3].id == "clock-2",
           "panel plugins round-trip with unique instance ids");

    panelconfig::writePlugins(s2, {});
    s2.sync();
    EXPECT(panelconfig::readPlugins(s2).isEmpty(), "empty panel plugins reads empty");
}

} // namespace

int main()
{
    testHotkeys();
    testAutostart();
    testQuicklaunch();
    testPanelPlugins();
    return foresttest::finish("record_lists_test");
}
