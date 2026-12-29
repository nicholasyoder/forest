// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "settings_upgrade_manager.h"
#include "appusage.h"
#include "hotkeyconfig.h"
#include "panel/panel-library/panelconfig.h"
#include "panel/panel-plugins/quicklaunch/quicklaunchconfig.h"
#include "panel/panel-plugins/taskbar/taskbarconfig.h"
#include "sessionconfig.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>

namespace {

void writeFile(const QString &path, const QString &text) {
    EXPECT(QDir().mkpath(QFileInfo(path).absolutePath()), "mkpath for settings fixture");
    QFile f(path);
    EXPECT(f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text), "open settings fixture");
    QTextStream(&f) << text;
}

void writeDefaults(const QString &defaultsDir, const QString &version = QStringLiteral("0.16.0")) {
    writeFile(defaultsDir + "/Forest.conf",
        QString("[General]\nneedDefaults=false\ntheme=Round-Dark\nversion=%1\n").arg(version));
    writeFile(defaultsDir + "/Panel.conf",
        "[General]\nposition=bottom\n");
}

QList<panelconfig::PluginEntry> applets(QSettings &settings) {
    return panelconfig::readPanels(settings).constFirst().applets;
}

} // namespace

int main(int argc, char **argv) {
    QTemporaryDir homeDir;
    QTemporaryDir cfgRoot;
    QTemporaryDir defaultsDir;
    EXPECT(homeDir.isValid() && cfgRoot.isValid() && defaultsDir.isValid(), "temp dirs valid");

    qputenv("HOME", homeDir.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", cfgRoot.path().toUtf8());
    qputenv("XDG_STATE_HOME", homeDir.filePath("state").toUtf8());
    qputenv("XDG_DATA_HOME", homeDir.filePath("data").toUtf8());
    qputenv("XDG_DATA_DIRS", homeDir.filePath("none").toUtf8());
    QStandardPaths::setTestModeEnabled(false);

    QCoreApplication app(argc, argv);

    writeDefaults(defaultsDir.path());

    // 1. Missing version copies missing defaults without clobbering existing user files.
    {
        const QString forestCfgDir = cfgRoot.filePath("Forest");
        writeFile(forestCfgDir + "/Panel.conf", "[General]\nposition=top\n");
        SettingsUpgradeManager mgr(nullptr, defaultsDir.path());
        mgr.perform_upgrades();

        QSettings forestConf(forestCfgDir + "/Forest.conf", QSettings::IniFormat);
        QSettings panelConf(forestCfgDir + "/Panel.conf", QSettings::IniFormat);
        EXPECT(forestConf.value("version").toString() == "0.16.0", "missing Forest.conf copied from defaults");
        EXPECT(panelConf.value("position").toString() == "top", "existing Panel.conf preserved without clobbering");
    }

    // 2. Full upgrade chain from v0.7.8 -> v0.16.0 (exercises 0.7.9 through 0.16.0).
    {
        QDir(cfgRoot.filePath("Forest")).removeRecursively();
        const QString forestCfgDir = cfgRoot.filePath("Forest");
        const QString desktopPrefix = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation).mid(1);

        writeFile(forestCfgDir + "/Forest.conf", QString(
            "[General]\n"
            "version=0.7.8\n"
            "needDefaults=true\n"
            "theme=Circle-Light\n\n"
            "[desktop]\n"
            "imagemode=3\n"
            "iconsize=32\n"
            "margins\\bottom=26\n\n"
            "[desktopicons]\n"
            "%1\\notes.txt=@Point(100 200)\n"
            "already_flat=@Point(10 20)\n\n"
            "[plugins]\n"
            "plug-0000\\name=desktop\n"
            "plug-0000\\enabled=true\n"
            "plug-0001\\name=oldsettings\n"
            "plug-0001\\settings-only=true\n\n"
            "[hotkeys]\n"
            "item-0001\\action=gnome-screenshot\n"
            "item-0001\\keysequence=Meta+S\n"
            "item-0002\\action=gnome-screenshot -w\n"
            "item-0002\\keysequence=Ctrl+Meta+S\n"
            "item-0003\\action=\"DBUS:bus=Session,service=org.forest,path=/org/forest/hotkeys,method=showdesktop\"\n"
            "item-0003\\keysequence=Meta+D\n"
            "item-0004\\action=\"DBUS:bus=Session,service=org.forest,path=/org/forest/panel/volume,method=volumeup\"\n"
            "item-0004\\keysequence=Volume Up\n"
            "item-0005\\action=\"bash -c \\\"brightnessctl set $((`brightnessctl get`+100))\\\"\"\n"
            "item-0005\\keysequence=Monitor Brightness Up\n"
            "item-0006\\action=my-custom-app --flag\n"
            "item-0006\\keysequence=Ctrl+Alt+T\n"
        ).arg(desktopPrefix));

        writeFile(forestCfgDir + "/Panel.conf",
            "[plugins]\n"
            "item-0001\\enabled=true\n"
            "item-0001\\path=seperator\n"
            "item-0002\\enabled=true\n"
            "item-0002\\path=/usr/lib/forest/panel/libclock.so\n"
            "item-0003\\enabled=false\n"
            "item-0003\\path=/usr/lib/forest/panel/libgpumonitor.so\n");

        writeFile(forestCfgDir + "/Temperature Monitor.conf",
            "[General]\n"
            "ChipIndex=0\n"
            "sensorlist=foo\n"
            "displayheight=10\n"
            "cpuBarenabled=true\n"
            "user_custom_key=keep\n");

        writeFile(forestCfgDir + "/Volume Manager.conf",
            "[General]\n"
            "autosave=true\n"
            "master=PCM\n"
            "step=5\n\n"
            "[Master]\n"
            "volume=80\n"
            "show=true\n");

        SettingsUpgradeManager mgr(nullptr, defaultsDir.path());
        mgr.perform_upgrades();

        QSettings forestConf("Forest", "Forest");
        EXPECT(forestConf.value("version").toString() == "0.16.0", "version bumped to 0.16.0");
        EXPECT(!forestConf.contains("needDefaults"), "0.7.9 removed needDefaults");
        EXPECT(forestConf.value("theme").toString() == "Circle-Light", "user theme preserved");

        // 0.10.0 dropped settings-only plugin; 0.16.0 migrated remaining plugins to array format.
        EXPECT(!forestConf.contains("plugins/plug-0000/name"), "0.16.0 removed legacy plug-NNNN app plugin groups");
        EXPECT(forestConf.value("plugins/size").toInt() == 1, "0.10.0 dropped settings-only plugin");
        EXPECT(forestConf.value("plugins/1/name").toString() == "desktop", "0.10.0 kept desktop plugin");

        // 0.11.1 wallpaper int mode 3 (Tile) -> Fill.
        EXPECT(forestConf.value("desktop/imagemode").toString() == "Fill", "0.11.1 converted Tile (3) -> Fill");

        // 0.12.0 desktop icons flattened and legacy 32px / margins dropped.
        EXPECT(forestConf.contains("desktopicons/notes.txt"), "0.12.0 flattened desktop icon key");
        EXPECT(forestConf.contains("desktopicons/already_flat"), "0.12.0 kept flat icon key");
        EXPECT(!forestConf.contains("desktop/iconsize"), "0.12.0 dropped legacy 32px iconsize");
        EXPECT(!forestConf.contains("desktop/margins/bottom"), "0.12.0 dropped legacy desktop/margins");

        // 0.9.0 + 0.10.0 + 0.11.1 + 0.13.0 + 0.16.0 hotkeys upgraded cleanly and migrated to array format.
        EXPECT(!forestConf.contains("hotkeys/item-0001/action"), "0.16.0 removed legacy item-NNNN hotkey groups");
        EXPECT(forestConf.value("hotkeys/1/action").toString() == "forest-screenshot", "0.9.0 migrated screenshot");
        EXPECT(forestConf.value("hotkeys/1/trigger").toString() == "LOGO+s", "0.11.1 migrated trigger");
        EXPECT(!forestConf.contains("hotkeys/1/keysequence"), "0.11.1 removed legacy keysequence");
        EXPECT(forestConf.value("hotkeys/2/action").toString() == "forest-screenshot --region",
            "0.9.0 migrated region screenshot");
        EXPECT(forestConf.value("hotkeys/3/action").toString().contains("interface=org.forest.showdesktop"),
            "0.9.0+0.13.0 migrated showdesktop with interface");
        EXPECT(forestConf.value("hotkeys/4/action").toString().contains("path=/org/forest/volume")
                && forestConf.value("hotkeys/4/action").toString().contains("method=volumeUp"),
            "0.13.0 migrated volume hotkey to services-app");
        EXPECT(forestConf.value("hotkeys/4/repeat").toBool(), "0.10.0 enabled repeat for volume");
        EXPECT(forestConf.value("hotkeys/4/allow_on_lockscreen").toBool(), "0.13.0 enabled lockscreen for volume");
        EXPECT(forestConf.value("hotkeys/5/action").toString().contains("path=/org/forest/brightness")
                && forestConf.value("hotkeys/5/action").toString().contains("method=brightnessUp"),
            "0.13.0 migrated brightnessctl to native D-Bus");
        EXPECT(forestConf.value("hotkeys/5/allow_on_lockscreen").toBool(), "0.13.0 enabled lockscreen for brightness");
        EXPECT(forestConf.value("hotkeys/6/action").toString() == "my-custom-app --flag",
            "custom user hotkey action untouched");
        EXPECT(forestConf.value("hotkeys/6/trigger").toString() == "CTRL+ALT+t",
            "custom user hotkey trigger converted");

        // 0.9.0 Lock screen hotkey added, converted to trigger by 0.11.1, and kept through 0.16.0 array migration.
        bool foundLock = false;
        for (const HotkeyEntry &entry : hotkeyconfig::readHotkeys(forestConf)) {
            if (entry.action == "loginctl lock-session" && entry.trigger == "LOGO+l")
                foundLock = true;
        }
        EXPECT(foundLock, "0.9.0 added Meta+L lock hotkey and 0.11.1 converted it to LOGO+l");

        // Panel.conf: 0.9.0 seperator -> separator; 0.16.0 array + applet names + ids, dropping disabled rows.
        QSettings panelConf("Forest", "Panel");
        const QList<panelconfig::PluginEntry> panelPlugs = applets(panelConf);
        EXPECT(panelPlugs.size() == 3 && panelPlugs[2].name == "stretcher", "0.16.0 migrated enabled panel plugins count");
        EXPECT(panelPlugs[0].name == "separator" && panelPlugs[0].id == "separator-1",
            "0.9.0+0.16.0 migrated separator with id");
        EXPECT(panelPlugs[1].name == "clock" && panelPlugs[1].id == "clock-1",
            "0.16.0 migrated panel plugin path to applet name");

        EXPECT(!QFile::exists(panelconfig::instanceFile("sensors-1")), "no instance file without the applet");

        // Temperature Monitor: 0.10.0 dropped legacy keys, kept unrelated user keys.
        QSettings sensorsConf("Forest", "Temperature Monitor");
        EXPECT(!sensorsConf.contains("ChipIndex") && !sensorsConf.contains("cpuBarenabled"),
            "0.10.0 dropped legacy sensor keys");
        EXPECT(sensorsConf.value("user_custom_key").toString() == "keep", "0.10.0 kept unrelated sensor key");

        // Volume Manager: 0.13.0 dropped ALSA keys, kept step.
        QSettings volConf("Forest", "Volume Manager");
        EXPECT(!volConf.contains("autosave") && !volConf.contains("master") && !volConf.contains("Master/volume"),
            "0.13.0 dropped legacy ALSA volume keys");
        EXPECT(volConf.value("step").toInt() == 5, "0.13.0 kept volume step");

        // 3. Idempotency: re-running perform_upgrades() makes zero changes.
        const QStringList keysBefore = forestConf.allKeys();
        SettingsUpgradeManager mgrAgain(nullptr, defaultsDir.path());
        mgrAgain.perform_upgrades();
        QSettings forestAfter("Forest", "Forest");
        EXPECT(forestAfter.allKeys() == keysBefore, "second perform_upgrades() is idempotent");
    }

    // 4. Custom desktop iconsize != 32 is NOT dropped by 0.12.0.
    {
        QDir(cfgRoot.filePath("Forest")).removeRecursively();
        writeFile(cfgRoot.filePath("Forest/Forest.conf"),
            "[General]\nversion=0.11.1\n\n[desktop]\niconsize=64\n");
        SettingsUpgradeManager mgr(nullptr, defaultsDir.path());
        mgr.perform_upgrades();
        QSettings forestConf("Forest", "Forest");
        EXPECT(forestConf.value("desktop/iconsize").toInt() == 64, "0.12.0 preserves non-32 custom iconsize");
    }

    // 5. 0.15.0 -> 0.16.0 migrates hand-numbered item-NNNN / plug-NNNN / launch-NNNN lists to QSettings arrays.
    {
        QDir(cfgRoot.filePath("Forest")).removeRecursively();
        writeDefaults(defaultsDir.path(), QStringLiteral("0.16.0"));
        const QString forestCfgDir = cfgRoot.filePath("Forest");

        writeFile(forestCfgDir + "/Forest.conf",
            "[General]\n"
            "version=0.15.0\n\n"
            "[hotkeys]\n"
            "item-0001\\description=Terminal\n"
            "item-0001\\trigger=LOGO+q\n"
            "item-0001\\action=qterminal\n"
            "item-0002\\description=Volume Up\n"
            "item-0002\\trigger=xf86audioraisevolume\n"
            "item-0002\\action=volup\n"
            "item-0002\\repeat=true\n"
            "item-0002\\repeat_interval=150\n"
            "item-0002\\allow_on_lockscreen=true\n\n"
            "[plugins]\n"
            "plug-0000\\enabled=true\n"
            "plug-0000\\name=desktop\n"
            "plug-0001\\enabled=true\n"
            "plug-0001\\name=panel\n");

        writeFile(forestCfgDir + "/Panel.conf",
            "[plugins]\n"
            "plug-0000\\enabled=true\n"
            "plug-0000\\path=/usr/lib64/forest/panel/libmainmenu.so\n"
            "plug-0001\\enabled=false\n"
            "plug-0001\\path=separator\n"
            "plug-0002\\enabled=true\n"
            "plug-0002\\path=separator\n");

        writeFile(forestCfgDir + "/Session.conf",
            "[General]\n"
            "launch_xdg_autostart=false\n\n"
            "[Autostart]\n"
            "item-0001\\command=nm-applet\n"
            "item-0002\\command=blueman-applet --tray\n");

        writeFile(forestCfgDir + "/Quicklaunch.conf",
            "[launchers]\n"
            "launch-0000=/usr/share/applications/a.desktop\n"
            "launch-0001=/usr/share/applications/b.desktop\n");

        SettingsUpgradeManager mgr(nullptr, defaultsDir.path());
        mgr.perform_upgrades();

        QSettings forestConf("Forest", "Forest");
        EXPECT(forestConf.value("version").toString() == "0.16.0", "version bumped to 0.16.0");
        EXPECT(!forestConf.contains("hotkeys/item-0001/action"), "0.16.0 removed legacy hotkey keys");
        const QList<HotkeyEntry> hotkeys = hotkeyconfig::readHotkeys(forestConf);
        EXPECT(hotkeys.size() == 2 && hotkeys[0].id == "1" && hotkeys[0].action == "qterminal"
               && hotkeys[1].id == "2" && hotkeys[1].repeat && hotkeys[1].repeatInterval == 150
               && hotkeys[1].allowOnLockscreen, "0.16.0 migrated hotkeys array");
        EXPECT(!forestConf.contains("plugins/plug-0000/name"), "0.16.0 removed legacy app plugin keys");
        EXPECT(forestConf.value("plugins/size").toInt() == 2
               && forestConf.value("plugins/1/name").toString() == "desktop"
               && forestConf.value("plugins/2/name").toString() == "panel", "0.16.0 migrated app plugins array");

        QSettings panelConf("Forest", "Panel");
        EXPECT(!panelConf.contains("plugins/plug-0000/path"), "0.16.0 removed legacy panel keys");
        EXPECT(!panelConf.contains("plugins/1/path"), "0.16.0 replaced legacy panel paths with names");
        const QList<panelconfig::PluginEntry> plugins = applets(panelConf);
        EXPECT(plugins.size() == 3 && plugins[2].name == "stretcher"
               && plugins[0].name == "mainmenu" && plugins[0].id == "mainmenu-1"
               && plugins[1].name == "separator" && plugins[1].id == "separator-1",
               "0.16.0 migrated enabled panel plugins to names and ids");

        QSettings sessionConf("Forest", "Session");
        EXPECT(!sessionConf.contains("Autostart/item-0001/command"), "0.16.0 removed legacy autostart keys");
        EXPECT(!sessionConf.value(sessionconfig::kLaunchXdgAutostart, true).toBool(), "0.16.0 preserved session general key");
        EXPECT(sessionconfig::readAutostartCommands(sessionConf) == QStringList({"nm-applet", "blueman-applet --tray"}),
               "0.16.0 migrated autostart array");

        QSettings qlConf("Forest", "Quicklaunch");
        EXPECT(!qlConf.contains("launchers/launch-0000"), "0.16.0 removed legacy quicklaunch keys");
        EXPECT(quicklaunchconfig::readLaunchers(qlConf)
               == QStringList({"/usr/share/applications/a.desktop", "/usr/share/applications/b.desktop"}),
               "0.16.0 migrated quicklaunch array");

        // Re-running after reverting version must not corrupt already-migrated arrays.
        forestConf.setValue("version", "0.15.0");
        forestConf.sync();
        SettingsUpgradeManager mgrAgain(nullptr, defaultsDir.path());
        mgrAgain.perform_upgrades();
        QSettings forestAfter("Forest", "Forest");
        QSettings panelAfter("Forest", "Panel");
        QSettings sessionAfter("Forest", "Session");
        QSettings qlAfter("Forest", "Quicklaunch");
        EXPECT(hotkeyconfig::readHotkeys(forestAfter).size() == 2, "0.16.0 hotkeys migration is idempotent");
        EXPECT(forestAfter.value("plugins/size").toInt() == 2, "0.16.0 app plugins migration is idempotent");
        EXPECT(applets(panelAfter).size() == 3, "0.16.0 panel migration is idempotent");
        EXPECT(sessionconfig::readAutostartCommands(sessionAfter).size() == 2, "0.16.0 autostart migration is idempotent");
        EXPECT(quicklaunchconfig::readLaunchers(qlAfter).size() == 2, "0.16.0 quicklaunch migration is idempotent");
    }

    // 6. Array-format Panel.conf with legacy path/enabled keys migrates cleanly to name/id.
    {
        QDir(cfgRoot.filePath("Forest")).removeRecursively();
        writeDefaults(defaultsDir.path(), QStringLiteral("0.16.0"));
        const QString forestCfgDir = cfgRoot.filePath("Forest");

        writeFile(forestCfgDir + "/Forest.conf", "[General]\nversion=0.15.0\n");
        writeFile(forestCfgDir + "/Panel.conf",
            "[plugins]\n"
            "1\\enabled=true\n"
            "1\\path=/usr/lib64/forest/panel/libclock.so\n"
            "2\\enabled=false\n"
            "2\\path=/usr/lib64/forest/panel/libgpumonitor.so\n"
            "3\\enabled=true\n"
            "3\\path=/usr/lib64/forest/panel/libclock.so\n"
            "size=3\n");

        SettingsUpgradeManager mgr(nullptr, defaultsDir.path());
        mgr.perform_upgrades();

        QSettings panelConf("Forest", "Panel");
        const QList<panelconfig::PluginEntry> plugins = applets(panelConf);
        EXPECT(plugins.size() == 3 && plugins[2].name == "stretcher"
               && plugins[0].name == "clock" && plugins[0].id == "clock-1"
               && plugins[1].name == "clock" && plugins[1].id == "clock-2",
               "array-format legacy Panel.conf migrated with distinct instance ids");
    }

    // 7. Main menu launch counts by name become usage scores by desktop ID.
    {
        QDir(cfgRoot.filePath("Forest")).removeRecursively();
        const QString forestCfgDir = cfgRoot.filePath("Forest");
        writeFile(homeDir.filePath("data/applications/org.app.One.desktop"),
            "[Desktop Entry]\nType=Application\nName=App One\nExec=true\n");
        writeFile(homeDir.filePath("data/applications/two.desktop"),
            "[Desktop Entry]\nType=Application\nName=App/Two\nExec=true\n");
        // Unlike any earlier size: QSettings misses a rewrite within one mtime tick otherwise.
        writeFile(forestCfgDir + "/Forest.conf", "[General]\ntheme=Circle-Light\nversion=0.15.0\n");
        writeFile(forestCfgDir + "/Main Menu.conf",
            "[General]\nmenuicon=/icon.png\n\n[hitCounts]\nApp%20One=3\nApp\\Two=5\nGone=9\nPower=7\n");

        SettingsUpgradeManager mgr(nullptr, defaultsDir.path());
        mgr.perform_upgrades();

        const AppUsage usage;
        EXPECT(usage.contains("org.app.One.desktop") && usage.contains("two.desktop")
               && usage.contains("power-manager.desktop"), "launch counts keyed by desktop ID");
        EXPECT(usage.rank("power-manager.desktop") > usage.rank("two.desktop")
               && usage.rank("two.desktop") > usage.rank("org.app.One.desktop"), "launch count order kept");
        QSettings menuConf("Forest", "Main Menu");
        EXPECT(menuConf.value("menuicon").toString() == "/icon.png", "other main menu settings kept");
        menuConf.beginGroup("hitCounts");
        EXPECT(menuConf.allKeys().isEmpty(), "old launch counts removed");
    }

    // 8. windowlist becomes taskbar in place with its settings; quicklaunch is left alone.
    {
        QDir(cfgRoot.filePath("Forest")).removeRecursively();
        const QString forestCfgDir = cfgRoot.filePath("Forest");
        writeFile(forestCfgDir + "/Forest.conf", "[General]\nversion=0.15.0\ntheme=Round-Light\n");
        writeFile(forestCfgDir + "/Panel.conf",
            "[plugins]\n"
            "plug-0000\\enabled=true\n"
            "plug-0000\\path=/usr/lib64/forest/panel/libquicklaunch.so\n"
            "plug-0001\\enabled=true\n"
            "plug-0001\\path=/usr/lib64/forest/panel/libwindowlist.so\n"
            "plug-0002\\enabled=true\n"
            "plug-0002\\path=/usr/lib64/forest/panel/libclock.so\n"
            "plug-0003\\enabled=true\n"
            "plug-0003\\path=/usr/lib64/forest/panel/libwindowlist.so\n");
        writeFile(forestCfgDir + "/Quicklaunch.conf", "[launchers]\nlaunch-0000=/a.desktop\n");
        writeFile(forestCfgDir + "/Window List.conf",
            "[General]\nshowthumbnails=false\npreviewsize=300\nmaxbuttonsize=220\n");

        SettingsUpgradeManager mgr(nullptr, defaultsDir.path());
        mgr.perform_upgrades();

        QSettings panelConf("Forest", "Panel");
        const QList<panelconfig::PluginEntry> plugins = applets(panelConf);
        EXPECT(plugins.size() == 4 && plugins[0].name == "quicklaunch"
               && plugins[1].name == "taskbar" && plugins[1].id == "taskbar-1"
               && plugins[2].name == "stretcher" && plugins[2].id == "stretcher-1"
               && plugins[3].name == "clock", "windowlist replaced in place by a single taskbar and a stretcher");
        QSettings taskbar("Forest", "Taskbar");
        EXPECT(!taskbar.value(taskbarconfig::showpreviews, true).toBool()
               && taskbar.value(taskbarconfig::previewsize).toInt() == 300
               && taskbar.value(taskbarconfig::maxbuttonsize).toInt() == 220, "windowlist settings carried over");
        EXPECT(taskbarconfig::readPins(taskbar).isEmpty(), "no pins added next to quicklaunch");
        QSettings qlConf("Forest", panelconfig::instanceSettings("quicklaunch-1"));
        EXPECT(quicklaunchconfig::readLaunchers(qlConf) == QStringList{"/a.desktop"}, "quicklaunch launchers kept");
    }

    // 9. A taskbar that was already added keeps its place and settings.
    {
        QDir(cfgRoot.filePath("Forest")).removeRecursively();
        const QString forestCfgDir = cfgRoot.filePath("Forest");
        writeFile(forestCfgDir + "/Forest.conf", "[General]\nversion=0.15.0\ntheme=Circle-Dark-Custom\n");
        writeFile(forestCfgDir + "/Panel.conf",
            "[plugins]\n1\\id=windowlist-1\n1\\name=windowlist\n2\\id=clock-1\n2\\name=clock\n"
            "3\\id=taskbar-1\n3\\name=taskbar\nsize=3\n");
        writeFile(forestCfgDir + "/Taskbar.conf", "[General]\ngrouped=true\n");
        writeFile(forestCfgDir + "/Window List.conf", "[General]\npreviewsize=400\n");

        SettingsUpgradeManager mgr(nullptr, defaultsDir.path());
        mgr.perform_upgrades();

        QSettings panelConf("Forest", "Panel");
        const QList<panelconfig::PluginEntry> plugins = applets(panelConf);
        EXPECT(plugins.size() == 3 && plugins[0].name == "clock" && plugins[1].id == "taskbar-1" && plugins[2].name == "stretcher",
               "windowlist dropped next to an existing taskbar");
        QSettings taskbar("Forest", "Taskbar");
        EXPECT(taskbar.value(taskbarconfig::grouped).toBool() && !taskbar.contains(taskbarconfig::previewsize),
               "existing taskbar settings untouched");
    }

    // 10. The flat panel becomes a group, and per-type settings a copy for each instance.
    {
        QDir(cfgRoot.filePath("Forest")).removeRecursively();
        const QString dir = cfgRoot.filePath("Forest");
        const auto run = [&] {
            SettingsUpgradeManager mgr(nullptr, defaultsDir.path());
            mgr.perform_upgrades();
        };
        writeFile(dir + "/Forest.conf", "[General]\nversion=0.15.0\ntheme=Circle-Light-Custom\n");
        writeFile(dir + "/Panel.conf",
            "[General]\nposition=Top\nautohide=true\nautohide_delay=250\n\n"
            "[plugins]\n1\\id=volume-1\n1\\name=volume\n2\\id=clock-1\n2\\name=clock\n"
            "3\\id=clock-7\n3\\name=clock\n4\\id=volume-2\n4\\name=volume\n5\\id=sensors-1\n5\\name=sensors\n"
            "6\\id=separator-1\n6\\name=separator\n7\\id=cpumonitor-1\n7\\name=cpumonitor\nsize=7\n");
        writeFile(dir + "/Clock.conf", "[General]\n12hour=false\n");
        writeFile(dir + "/Temperature Monitor.conf", "[General]\nhiddenbars=a/b, c/d\nTimeUpdat=9\n");
        writeFile(dir + "/GPU Monitor.conf", "[General]\nwidth=77\n");
        writeFile(dir + "/Volume Manager.conf", "[General]\nstep=3\n");
        run();

        QSettings panel("Forest", "Panel");
        EXPECT(panelconfig::readPanels(panel).size() == 1 && panel.value("panel-1/position") == "Top"
               && panel.value("panel-1/autohide").toBool() && panel.value("panel-1/autohide_delay").toInt() == 250,
               "panel settings moved into its group");
        EXPECT(!panel.contains("position") && !panel.contains("autohide") && !panel.contains("plugins/size"),
               "flat panel keys removed");
        QStringList ids;
        for (const panelconfig::PluginEntry &entry : applets(panel))
            ids.append(entry.id);
        EXPECT(ids == QStringList({"volume-1", "clock-1", "clock-7", "sensors-1", "separator-1", "cpumonitor-1", "stretcher-1"}),
               "IDs kept, duplicate single applet dropped");
        for (const char *id : {"clock-1", "clock-7"})
            EXPECT(!QSettings("Forest", panelconfig::instanceSettings(id)).value("12hour", true).toBool(), "clock settings copied");
        QSettings sensors("Forest", panelconfig::instanceSettings("sensors-1"));
        EXPECT(sensors.value("hiddensensors").toStringList() == QStringList({"a/b", "c/d"}) && !sensors.contains("hiddenbars")
               && sensors.value("TimeUpdat").toInt() == 9, "sensor selection renamed");
        EXPECT(!QFile::exists(dir + "/Clock.conf") && !QFile::exists(dir + "/Temperature Monitor.conf"), "old files removed");
        EXPECT(QFile::exists(dir + "/GPU Monitor.conf") && QFile::exists(dir + "/Volume Manager.conf"),
               "files of absent and single applets kept");
        EXPECT(!QFile::exists(panelconfig::instanceFile("cpumonitor-1")), "no file made from nothing");

        // Again, after the user changed an instance.
        QSettings("Forest", panelconfig::instanceSettings("clock-7")).setValue("12hour", true);
        const QStringList before = panel.allKeys();
        QSettings("Forest", "Forest").setValue("version", "0.15.0");
        run();
        QSettings after("Forest", "Panel");
        after.sync();
        EXPECT(after.allKeys() == before
               && QSettings("Forest", panelconfig::instanceSettings("clock-7")).value("12hour").toBool(), "repeat changes nothing");
    }

    // An already grouped Panel.conf gets one stretcher per panel, once.
    {
        QSettings panel("Forest", "Panel");
        panel.clear();
        panelconfig::writeApplets(panel, "panel-1", {{"clock", "clock-1"}});
        panelconfig::writeApplets(panel, "panel-2", {{"taskbar", "taskbar-1"}, {"clock", "clock-2"}});
        panel.sync();
        for (int i = 0; i < 2; ++i) {
            QSettings("Forest", "Forest").setValue("version", "0.15.0");
            SettingsUpgradeManager mgr(nullptr, defaultsDir.path());
            mgr.perform_upgrades();
            panel.sync();
            QStringList ids;
            for (const panelconfig::PluginEntry &entry : panelconfig::allApplets(panelconfig::readPanels(panel)))
                ids.append(entry.id);
            EXPECT(ids == QStringList({"clock-1", "stretcher-1", "taskbar-1", "stretcher-2", "clock-2"}),
                   "stretcher added after the taskbar, or at the end");
        }
    }

    // 11. The shipped panel defaults parse, with the default launchers pinned in the taskbar.
    {
        QSettings panelConf(FOREST_SOURCE_DIR "/etc/forest/Panel.conf", QSettings::IniFormat);
        QStringList names;
        for (const panelconfig::PluginEntry &entry : applets(panelConf))
            names.append(entry.name);
        EXPECT(names.size() == panelConf.value("panel-1/applets/size").toInt() && names.count("taskbar") == 1
               && names.indexOf("stretcher") == names.indexOf("taskbar") + 1
               && !names.contains("quicklaunch"), "default panel uses the taskbar");
        QSettings taskbar(FOREST_SOURCE_DIR "/etc/forest/Taskbar.conf", QSettings::IniFormat);
        EXPECT(taskbarconfig::readPins(taskbar) == QStringList({"forest-settings.desktop", "qterminal.desktop"}),
               "default pins");
    }

    // 12. 0.16.0 -> 0.17.0 switches the old default wallpaper path to forest.svg, leaving custom paths alone.
    {
        QDir(cfgRoot.filePath("Forest")).removeRecursively();
        writeDefaults(defaultsDir.path(), QStringLiteral("0.17.0"));
        const QString dir = cfgRoot.filePath("Forest");

        writeFile(dir + "/Forest.conf",
            "[General]\nversion=0.16.0\n\n[desktop]\nwallpaper=/usr/share/wallpapers/forest/forest.jpg\n");
        SettingsUpgradeManager(nullptr, defaultsDir.path()).perform_upgrades();
        QSettings migrated("Forest", "Forest");
        EXPECT(migrated.value("version").toString() == "0.17.0", "version bumped to 0.17.0");
        EXPECT(migrated.value("desktop/wallpaper").toString() == "/usr/share/wallpapers/forest/forest.svg",
               "default forest.jpg migrated to forest.svg");

        // Custom wallpaper stays untouched.
        writeFile(dir + "/Forest.conf",
            "[General]\nversion=0.16.0\n\n[desktop]\nwallpaper=/home/user/custom.jpg\n");
        SettingsUpgradeManager(nullptr, defaultsDir.path()).perform_upgrades();
        QSettings custom("Forest", "Forest");
        custom.sync();
        EXPECT(custom.value("desktop/wallpaper").toString() == "/home/user/custom.jpg",
               "custom wallpaper untouched by 0.17.0 upgrade");
    }

    // 13. Non-live directory upgrade (used for desktop profiles) stays isolated and skips absent files.
    {
        QTemporaryDir isolated;
        EXPECT(isolated.isValid(), "isolated temp dir valid");
        const QString dir = isolated.path();

        writeFile(dir + "/Forest.conf",
            "[General]\nversion=0.11.0\ntheme=Round-Dark\n\n"
            "[desktop]\nwallpaper=/usr/share/wallpapers/forest/forest.jpg\nimagemode=2\n");
        writeFile(dir + "/Panel.conf",
            "[General]\nposition=Top\n\n[plugins]\n"
            "plug-0001\\path=/usr/lib/forest/panel/libclock.so\nplug-0001\\enabled=true\n");
        writeFile(dir + "/Clock.conf", "[General]\nformat=HH:mm\n");

        SettingsUpgradeManager mgr(nullptr, QString(), dir);
        mgr.upgrade_to_version(QStringLiteral("0.17.0"));

        QSettings upgraded(dir + "/Forest.conf", QSettings::IniFormat);
        EXPECT(upgraded.value("version").toString() == "0.17.0", "isolated version bumped");
        EXPECT(upgraded.value("desktop/wallpaper").toString() == "/usr/share/wallpapers/forest/forest.svg",
               "isolated wallpaper upgraded");
        EXPECT(upgraded.value("desktop/imagemode").toString() == "Stretch", "isolated imagemode upgraded");
        EXPECT(!upgraded.contains("hotkeys/size"), "non-live upgrade did not synthesize hotkeys");
        EXPECT(!QFileInfo::exists(dir + "/Session.conf"), "absent Session.conf not created");
        EXPECT(!QFileInfo::exists(dir + "/Volume Manager.conf"), "absent Volume Manager.conf not created");
        EXPECT(QFileInfo::exists(dir + "/panel/clock-1.conf"), "Clock.conf migrated inside isolated dir");
        QSettings liveForest("Forest", "Forest");
        EXPECT(liveForest.value("desktop/wallpaper").toString() == "/home/user/custom.jpg",
               "live config untouched by isolated directory upgrade");
    }

    return foresttest::finish("settings_upgrade");
}
