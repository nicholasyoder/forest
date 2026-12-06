// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "forest/settings_upgrade_manager.h"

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

void writeDefaults(const QString &defaultsDir, const QString &version = QStringLiteral("0.13.0")) {
    writeFile(defaultsDir + "/Forest.conf",
        QString("[General]\nneedDefaults=false\ntheme=Round-Dark\nversion=%1\n").arg(version));
    writeFile(defaultsDir + "/Panel.conf",
        "[General]\nposition=bottom\n");
}

} // namespace

int main(int argc, char **argv) {
    QTemporaryDir homeDir;
    QTemporaryDir cfgRoot;
    QTemporaryDir defaultsDir;
    EXPECT(homeDir.isValid() && cfgRoot.isValid() && defaultsDir.isValid(), "temp dirs valid");

    qputenv("HOME", homeDir.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", cfgRoot.path().toUtf8());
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
        EXPECT(forestConf.value("version").toString() == "0.13.0", "missing Forest.conf copied from defaults");
        EXPECT(panelConf.value("position").toString() == "top", "existing Panel.conf preserved without clobbering");
    }

    // 2. Full upgrade chain from v0.7.8 -> v0.13.0 (exercises 0.7.9, 0.9.0, 0.10.0, 0.10.1, 0.11.1, 0.12.0, 0.13.0).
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
            "item-0001\\path=seperator\n"
            "item-0002\\path=/usr/lib/forest/panel/libclock.so\n");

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
        EXPECT(forestConf.value("version").toString() == "0.13.0", "version bumped to 0.13.0");
        EXPECT(!forestConf.contains("needDefaults"), "0.7.9 removed needDefaults");
        EXPECT(forestConf.value("theme").toString() == "Circle-Light", "user theme preserved");

        // 0.10.0 settings-only plugin dropped, real plugin kept.
        EXPECT(!forestConf.contains("plugins/plug-0001/name"), "0.10.0 dropped settings-only plugin");
        EXPECT(forestConf.value("plugins/plug-0000/name").toString() == "desktop", "0.10.0 kept desktop plugin");

        // 0.11.1 wallpaper int mode 3 (Tile) -> Fill.
        EXPECT(forestConf.value("desktop/imagemode").toString() == "Fill", "0.11.1 converted Tile (3) -> Fill");

        // 0.12.0 desktop icons flattened and legacy 32px / margins dropped.
        EXPECT(forestConf.contains("desktopicons/notes.txt"), "0.12.0 flattened desktop icon key");
        EXPECT(forestConf.contains("desktopicons/already_flat"), "0.12.0 kept flat icon key");
        EXPECT(!forestConf.contains("desktop/iconsize"), "0.12.0 dropped legacy 32px iconsize");
        EXPECT(!forestConf.contains("desktop/margins/bottom"), "0.12.0 dropped legacy desktop/margins");

        // 0.9.0 + 0.10.0 + 0.11.1 + 0.13.0 hotkeys upgraded cleanly without clobbering custom hotkey.
        EXPECT(forestConf.value("hotkeys/item-0001/action").toString() == "forest-screenshot", "0.9.0 migrated screenshot");
        EXPECT(forestConf.value("hotkeys/item-0001/trigger").toString() == "LOGO+s", "0.11.1 migrated trigger");
        EXPECT(!forestConf.contains("hotkeys/item-0001/keysequence"), "0.11.1 removed legacy keysequence");
        EXPECT(forestConf.value("hotkeys/item-0002/action").toString() == "forest-screenshot --region",
            "0.9.0 migrated region screenshot");
        EXPECT(forestConf.value("hotkeys/item-0003/action").toString().contains("interface=org.forest.showdesktop"),
            "0.9.0+0.13.0 migrated showdesktop with interface");
        EXPECT(forestConf.value("hotkeys/item-0004/action").toString().contains("path=/org/forest/volume")
                && forestConf.value("hotkeys/item-0004/action").toString().contains("method=volumeUp"),
            "0.13.0 migrated volume hotkey to services-app");
        EXPECT(forestConf.value("hotkeys/item-0004/repeat").toBool(), "0.10.0 enabled repeat for volume");
        EXPECT(forestConf.value("hotkeys/item-0004/allow_on_lockscreen").toBool(), "0.13.0 enabled lockscreen for volume");
        EXPECT(forestConf.value("hotkeys/item-0005/action").toString().contains("path=/org/forest/brightness")
                && forestConf.value("hotkeys/item-0005/action").toString().contains("method=brightnessUp"),
            "0.13.0 migrated brightnessctl to native D-Bus");
        EXPECT(forestConf.value("hotkeys/item-0005/allow_on_lockscreen").toBool(), "0.13.0 enabled lockscreen for brightness");
        EXPECT(forestConf.value("hotkeys/item-0006/action").toString() == "my-custom-app --flag",
            "custom user hotkey action untouched");
        EXPECT(forestConf.value("hotkeys/item-0006/trigger").toString() == "CTRL+ALT+t",
            "custom user hotkey trigger converted");

        // 0.9.0 Lock screen hotkey added (and then converted to trigger by 0.11.1).
        bool foundLock = false;
        forestConf.beginGroup("hotkeys");
        for (const QString &child : forestConf.childGroups()) {
            if (forestConf.value(child + "/action").toString() == "loginctl lock-session"
                && forestConf.value(child + "/trigger").toString() == "LOGO+l")
                foundLock = true;
        }
        forestConf.endGroup();
        EXPECT(foundLock, "0.9.0 added Meta+L lock hotkey and 0.11.1 converted it to LOGO+l");

        // Panel.conf: 0.9.0 seperator -> separator; 0.10.1 /usr/lib/forest -> FOREST_LIB_DIR.
        QSettings panelConf("Forest", "Panel");
        EXPECT(panelConf.value("plugins/item-0001/path").toString() == "separator", "0.9.0 fixed separator spelling");
        EXPECT(panelConf.value("plugins/item-0002/path").toString() == QString(FOREST_LIB_DIR) + "/panel/libclock.so",
            "0.10.1 migrated panel plugin libdir");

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

    return foresttest::finish("settings_upgrade");
}
