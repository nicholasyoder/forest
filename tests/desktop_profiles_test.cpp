// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "desktopprofiles.h"
#include "desktopconfig.h"
#include "desktopprofilessettings.h"
#include "panelconfig.h"
#include "quicklaunchconfig.h"
#include "taskbarconfig.h"
#include "undobar.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextStream>
#include <forest-theme/foresttheme.h>

namespace {

void writeFile(const QString &path, const QString &text)
{
    EXPECT(QDir().mkpath(QFileInfo(path).absolutePath()), "mkpath");
    QFile f(path);
    EXPECT(f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text), "open write");
    QTextStream(&f) << text;
}

void createDummyApplet(const QString &appletDir, const QString &name)
{
    writeFile(QDir(appletDir).filePath(QStringLiteral("lib") + name + QStringLiteral(".so")),
              QStringLiteral("stub"));
}

desktopprofiles::Paths makePaths(const QTemporaryDir &root)
{
    desktopprofiles::Paths p;
    p.systemProfilesDir = root.filePath(QStringLiteral("sys-profiles"));
    p.userProfilesDir = root.filePath(QStringLiteral("user-profiles"));
    p.configDir = root.filePath(QStringLiteral("config/Forest"));
    p.themesDir = QStringLiteral(TEST_THEMES_DIR);
    p.appletDir = root.filePath(QStringLiteral("applets"));
    p.currentVersion = QStringLiteral("0.17.0");

    QDir().mkpath(p.systemProfilesDir);
    QDir().mkpath(p.userProfilesDir);
    QDir().mkpath(p.configDir);
    QDir().mkpath(p.appletDir);

    for (const QString &name : {QStringLiteral("mainmenu"), QStringLiteral("taskbar"),
                                QStringLiteral("clock"), QStringLiteral("sensors"),
                                QStringLiteral("quicklaunch"), QStringLiteral("systray")}) {
        createDummyApplet(p.appletDir, name);
    }
    return p;
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir homeDir;
    QTemporaryDir root;
    EXPECT(homeDir.isValid() && root.isValid(), "temp dirs valid");

    qputenv("HOME", homeDir.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", homeDir.filePath(QStringLiteral("cfg")).toUtf8());
    qputenv("XDG_DATA_HOME", homeDir.filePath(QStringLiteral("data")).toUtf8());
    qputenv("XDG_STATE_HOME", homeDir.filePath(QStringLiteral("state")).toUtf8());
    QStandardPaths::setTestModeEnabled(false);

    QApplication app(argc, argv);

    // 1. Save, switch, Previous setup backup, Undo, and left-alone preservation.
    {
        const desktopprofiles::Paths p = makePaths(root);

        writeFile(p.configDir + "/Forest.conf",
            "[General]\n"
            "version=0.17.0\n"
            "theme=Round-Dark\n"
            "accent_color=#3584e4\n"
            "icon_theme=Papirus-Dark\n"
            "ui_size=120\n"
            "ui_text_size=110\n\n"
            "[fonts]\n"
            "ui_family=Inter\n"
            "ui_size=11\n\n"
            "[desktop]\n"
            "wallpapertype=Image\n"
            "wallpaper=/tmp/a.png\n"
            "imagemode=Fill\n\n"
            "[desktopicons]\n"
            "readme.txt=@Point(42 84)\n\n"
            "[hotkeys]\n"
            "1\\action=qterminal\n"
            "1\\trigger=LOGO+q\n"
            "size=1\n");

        writeFile(p.configDir + "/Main Menu.conf",
            "[General]\n"
            "menuicon=start-here-symbolic\n");

        writeFile(p.configDir + "/Taskbar.conf",
            "[General]\n"
            "grouped=true\n"
            "openpins=inplace\n"
            "separator=false\n"
            "showpreviews=false\n"
            "previewsize=300\n"
            "elsewhere=show\n"
            "maxbuttonsize=200\n\n"
            "[pins]\n"
            "1\\app=firefox.desktop\n"
            "2\\app=qterminal.desktop\n"
            "size=2\n");

        writeFile(p.configDir + "/Panel.conf",
            "[General]\n"
            "panels=panel-1, panel-2\n\n"
            "[panel-1]\n"
            "position=Top\n"
            "length=full\n"
            "alignment=center\n"
            "autohide=false\n"
            "autohide_delay=1000\n"
            "size=110\n"
            "applets\\1\\name=mainmenu\n"
            "applets\\1\\id=mainmenu-1\n"
            "applets\\2\\name=stretcher\n"
            "applets\\2\\id=stretcher-1\n"
            "applets\\3\\name=clock\n"
            "applets\\3\\id=clock-1\n"
            "applets\\size=3\n\n"
            "[panel-2]\n"
            "position=Bottom\n"
            "length=contents\n"
            "alignment=center\n"
            "autohide=true\n"
            "autohide_delay=500\n"
            "size=140\n"
            "applets\\1\\name=taskbar\n"
            "applets\\1\\id=taskbar-1\n"
            "applets\\2\\name=quicklaunch\n"
            "applets\\2\\id=quicklaunch-1\n"
            "applets\\3\\name=sensors\n"
            "applets\\3\\id=sensors-1\n"
            "applets\\size=3\n");

        writeFile(p.configDir + "/panel/clock-1.conf", "[General]\nformat=HH:mm:ss\n");
        writeFile(p.configDir + "/panel/sensors-1.conf", "[General]\nunit=F\n");
        writeFile(p.configDir + "/panel/quicklaunch-1.conf",
            "[launchers]\n1\\path=/usr/share/applications/a.desktop\nsize=1\n");

        // Save Profile A without fonts/wallpaper.
        const QString idA = desktopprofiles::generateId(QStringLiteral("Top & Dock!"), p);
        EXPECT(idA == QLatin1String("top-dock"), "slugified profile ID");
        EXPECT(desktopprofiles::generateId(QStringLiteral("Previous"), p) == QLatin1String("profile"),
               "reserved 'previous' ID avoided");

        desktopprofiles::SaveOptions optsA;
        optsA.name = QStringLiteral("Top & Dock");
        optsA.description = QStringLiteral("Top bar and bottom dock");
        optsA.includeFonts = false;
        optsA.includeWallpaper = false;
        QString err;
        EXPECT(desktopprofiles::saveCurrent(idA, optsA, &err, p), "save Profile A");
        desktopprofiles::setActiveProfileId(idA, p);

        // Verify saved Profile A omitted excluded items.
        EXPECT(!QFileInfo::exists(p.userProfilesDir + "/top-dock/panel/quicklaunch-1.conf"),
               "quicklaunch launchers not saved in profile");
        {
            QSettings savedTaskbar(p.userProfilesDir + "/top-dock/Taskbar.conf", QSettings::IniFormat);
            EXPECT(taskbarconfig::readPins(savedTaskbar).isEmpty(), "taskbar pins not saved in profile");
            EXPECT(savedTaskbar.value("grouped").toBool(), "taskbar general settings saved");
            QSettings savedProfile(p.userProfilesDir + "/top-dock/profile.conf", QSettings::IniFormat);
            EXPECT(!savedProfile.contains("hotkeys/size"), "hotkeys excluded");
            EXPECT(!savedProfile.contains("desktopicons/readme.txt"), "desktopicons excluded");
            EXPECT(!savedProfile.contains("fonts/ui_family"), "fonts excluded when unchecked");
            EXPECT(!savedProfile.contains("desktop/wallpaper"), "wallpaper excluded when unchecked");
        }
        EXPECT(!desktopprofiles::isModified(idA, p), "freshly saved profile is unmodified");

        // Changing left-alone settings does not mark the profile modified.
        {
            QSettings liveTaskbar(p.configDir + "/Taskbar.conf", QSettings::IniFormat);
            taskbarconfig::writePins(liveTaskbar, {QStringLiteral("code.desktop")});
            liveTaskbar.sync();
            QSettings liveQl(p.configDir + "/panel/quicklaunch-1.conf", QSettings::IniFormat);
            quicklaunchconfig::writeLaunchers(liveQl, {QStringLiteral("/tmp/x.desktop"), QStringLiteral("/tmp/y.desktop")});
            liveQl.sync();
        }
        EXPECT(!desktopprofiles::isModified(idA, p), "pins and quicklaunch edits do not mark profile modified");

        // Mutate live setup into Profile B (default accent, auto text size, 1 panel, fonts + wallpaper included).
        {
            QSettings liveForest(p.configDir + "/Forest.conf", QSettings::IniFormat);
            liveForest.setValue("theme", "Circle-Light");
            liveForest.remove("accent_color");
            liveForest.setValue("icon_theme", "Papirus-Light");
            liveForest.remove("ui_size");
            liveForest.remove("ui_text_size");
            foresttheme::writeSystemFont(liveForest, {QStringLiteral("Noto Sans"), 12.0, {}});
            liveForest.beginGroup("desktop");
            wallpaper::Config wp;
            wp.type = wallpaper::Type::SolidColor;
            wp.color = QColor(0x11, 0x22, 0x33);
            desktopconfig::writeWallpaper(liveForest, wp);
            liveForest.endGroup();
            liveForest.sync();

            QSettings liveMenu(p.configDir + "/Main Menu.conf", QSettings::IniFormat);
            liveMenu.remove("menuicon");
            liveMenu.sync();

            QSettings liveTaskbar(p.configDir + "/Taskbar.conf", QSettings::IniFormat);
            liveTaskbar.setValue("grouped", false);
            liveTaskbar.sync();

            writeFile(p.configDir + "/Panel.conf",
                "[General]\n"
                "panels=panel-1\n\n"
                "[panel-1]\n"
                "position=Bottom\n"
                "length=full\n"
                "alignment=center\n"
                "applets\\1\\name=mainmenu\n"
                "applets\\1\\id=mainmenu-1\n"
                "applets\\2\\name=taskbar\n"
                "applets\\2\\id=taskbar-1\n"
                "applets\\3\\name=clock\n"
                "applets\\3\\id=clock-1\n"
                "applets\\size=3\n");
            QFile::remove(p.configDir + "/panel/clock-1.conf");
        }
        EXPECT(desktopprofiles::isModified(idA, p), "modified live config detected");

        const QString idB = desktopprofiles::generateId(QStringLiteral("Classic"), p);
        desktopprofiles::SaveOptions optsB;
        optsB.name = QStringLiteral("Classic");
        optsB.includeFonts = true;
        optsB.includeWallpaper = true;
        EXPECT(desktopprofiles::saveCurrent(idB, optsB, &err, p), "save Profile B");
        desktopprofiles::setActiveProfileId(idB, p);
        EXPECT(!desktopprofiles::isModified(idB, p), "Profile B unmodified");

        // Switch from B -> A!
        const desktopprofiles::ApplyResult resA = desktopprofiles::applyFiles(idA, true, p);
        EXPECT(resA.ok, "apply Profile A succeeded");
        EXPECT(resA.warnings.isEmpty(), "no warnings for Profile A");
        EXPECT(resA.panelsChanged, "panels changed");
        EXPECT(resA.keptAppletIds.contains("mainmenu-1") && resA.keptAppletIds.contains("taskbar-1")
               && resA.keptAppletIds.contains("clock-1"), "kept applets scheduled for reloadapplet");
        EXPECT(desktopprofiles::activeProfileId(p) == idA, "active profile updated to A");
        EXPECT(!desktopprofiles::isModified(idA, p), "A is unmodified right after apply");
        EXPECT(desktopprofiles::find(QLatin1String(desktopprofiles::kPreviousProfileId), p).has_value(),
               "Previous setup backup created");

        // Verify A's settings applied while B's fonts/wallpaper/pins/hotkeys/quicklaunch stayed intact.
        {
            QSettings liveForest(p.configDir + "/Forest.conf", QSettings::IniFormat);
            EXPECT(liveForest.value("theme").toString() == "Round-Dark", "theme restored");
            EXPECT(liveForest.value("accent_color").toString() == "#3584e4", "accent restored");
            EXPECT(liveForest.value("icon_theme").toString() == "Papirus-Dark", "icon theme restored");
            EXPECT(liveForest.value("ui_size").toInt() == 120, "ui_size restored");
            EXPECT(liveForest.value("ui_text_size").toInt() == 110, "ui_text_size restored");
            EXPECT(foresttheme::readSystemFont(liveForest).family == "Noto Sans", "fonts left alone");
            liveForest.beginGroup("desktop");
            EXPECT(desktopconfig::readWallpaper(liveForest).type == wallpaper::Type::SolidColor, "wallpaper left alone");
            liveForest.endGroup();
            EXPECT(liveForest.value("hotkeys/1/action").toString() == "qterminal", "hotkeys left alone");
            EXPECT(liveForest.contains("desktopicons/readme.txt"), "desktopicons left alone");

            QSettings liveTaskbar(p.configDir + "/Taskbar.conf", QSettings::IniFormat);
            EXPECT(liveTaskbar.value("grouped").toBool(), "taskbar grouped restored");
            EXPECT(taskbarconfig::readPins(liveTaskbar) == QStringList{QStringLiteral("code.desktop")},
                   "taskbar pins left alone");

            QSettings liveMenu(p.configDir + "/Main Menu.conf", QSettings::IniFormat);
            EXPECT(liveMenu.value("menuicon").toString() == "start-here-symbolic", "menuicon restored");

            QSettings liveClock(p.configDir + "/panel/clock-1.conf", QSettings::IniFormat);
            EXPECT(liveClock.value("format").toString() == "HH:mm:ss", "clock instance settings restored");

            QSettings liveQl(p.configDir + "/panel/quicklaunch-1.conf", QSettings::IniFormat);
            EXPECT(quicklaunchconfig::readLaunchers(liveQl)
                   == QStringList({QStringLiteral("/tmp/x.desktop"), QStringLiteral("/tmp/y.desktop")}),
                   "quicklaunch launchers preserved");
        }

        // Now Undo (apply "previous"): must restore B including default accent, auto text size, 1 panel, and clear clock-1.conf!
        const desktopprofiles::ApplyResult resUndo = desktopprofiles::applyFiles(
            QLatin1String(desktopprofiles::kPreviousProfileId), true, p);
        EXPECT(resUndo.ok, "undo apply succeeded");
        EXPECT(desktopprofiles::activeProfileId(p) == idB, "undo restored previous active profile ID");
        EXPECT(!desktopprofiles::isModified(idB, p), "Profile B matches after undo");
        EXPECT(resUndo.unusedInstanceFiles.contains(p.configDir + "/panel/sensors-1.conf"),
               "removed sensors-1.conf queued for post-reload cleanup");
        EXPECT(!resUndo.unusedInstanceFiles.contains(p.configDir + "/panel/quicklaunch-1.conf"),
               "quicklaunch-1.conf preserved even though Profile B has no quicklaunch");
        {
            QSettings liveForest(p.configDir + "/Forest.conf", QSettings::IniFormat);
            EXPECT(liveForest.value("theme").toString() == "Circle-Light", "undo theme");
            EXPECT(!liveForest.contains("accent_color"), "undo cleared accent_color to theme default");
            EXPECT(!liveForest.contains("ui_size"), "undo cleared ui_size to 100%");
            EXPECT(!liveForest.contains("ui_text_size"), "undo cleared ui_text_size to auto");
            EXPECT(!QFileInfo::exists(p.configDir + "/panel/clock-1.conf"),
                   "undo reset clock-1.conf back to default");
            EXPECT(QFileInfo::exists(p.configDir + "/panel/quicklaunch-1.conf"),
                   "quicklaunch-1.conf still on disk when Profile B has no quicklaunch");
        }
        // Simulate post-reload cleanup.
        for (const QString &f : resUndo.unusedInstanceFiles)
            QFile::remove(f);
        EXPECT(!QFileInfo::exists(p.configDir + "/panel/sensors-1.conf"), "sensors-1.conf deleted after reload");

        // Update active profile in place.
        {
            QSettings liveForest(p.configDir + "/Forest.conf", QSettings::IniFormat);
            liveForest.setValue("ui_size", 135);
            liveForest.sync();
        }
        EXPECT(desktopprofiles::isModified(idB, p), "ui_size change marks B modified");
        EXPECT(desktopprofiles::updateProfile(idB, &err, p), "updateProfile B");
        EXPECT(!desktopprofiles::isModified(idB, p), "B unmodified after updateProfile");

        // Rename & delete user profile.
        EXPECT(desktopprofiles::renameProfile(idB, QStringLiteral("Classic Renamed"), QStringLiteral("New desc"), &err, p),
               "renameProfile");
        const auto renamed = desktopprofiles::find(idB, p);
        EXPECT(renamed && renamed->name == "Classic Renamed" && renamed->description == "New desc",
               "renamed metadata persisted");
        EXPECT(desktopprofiles::deleteProfile(idB, &err, p), "deleteProfile");
        EXPECT(!desktopprofiles::find(idB, p).has_value(), "deleted profile gone");
        EXPECT(desktopprofiles::activeProfileId(p).isEmpty(), "deleting active profile clears active");
    }

    // 2. Quicklaunch carryover across different instance IDs and intermediate profiles with no quicklaunch.
    {
        QTemporaryDir sub;
        EXPECT(sub.isValid(), "sub temp dir valid");
        const desktopprofiles::Paths p = makePaths(sub);

        writeFile(p.configDir + "/Panel.conf",
            "[General]\npanels=panel-1\n\n"
            "[panel-1]\nposition=Bottom\n"
            "applets\\1\\name=quicklaunch\napplets\\1\\id=quicklaunch-1\napplets\\size=1\n");
        writeFile(p.configDir + "/panel/quicklaunch-1.conf",
            "[launchers]\n1\\path=/tmp/one.desktop\n2\\path=/tmp/two.desktop\nsize=2\n");

        // Profile with no quicklaunch.
        writeFile(p.userProfilesDir + "/no-ql/profile.conf",
            "[Profile]\nname=No QL\nversion=0.17.0\nsnapshot=true\n");
        writeFile(p.userProfilesDir + "/no-ql/Panel.conf",
            "[General]\npanels=panel-1\n\n[panel-1]\nposition=Top\n"
            "applets\\1\\name=clock\napplets\\1\\id=clock-1\napplets\\size=1\n");

        // Profile with quicklaunch-2.
        writeFile(p.userProfilesDir + "/ql-two/profile.conf",
            "[Profile]\nname=QL Two\nversion=0.17.0\nsnapshot=true\n");
        writeFile(p.userProfilesDir + "/ql-two/Panel.conf",
            "[General]\npanels=panel-1\n\n[panel-1]\nposition=Left\n"
            "applets\\1\\name=quicklaunch\napplets\\1\\id=quicklaunch-2\napplets\\size=1\n");

        // Switch -> no-ql: quicklaunch-1.conf must survive.
        const auto r1 = desktopprofiles::applyFiles(QStringLiteral("no-ql"), false, p);
        EXPECT(r1.ok, "apply no-ql");
        EXPECT(r1.unusedInstanceFiles.isEmpty(), "quicklaunch-1.conf not marked unused");
        EXPECT(QFileInfo::exists(p.configDir + "/panel/quicklaunch-1.conf"), "quicklaunch-1.conf kept");

        // Switch -> ql-two: quicklaunch-1.conf launchers carried to quicklaunch-2.conf, old file queued for cleanup.
        const auto r2 = desktopprofiles::applyFiles(QStringLiteral("ql-two"), false, p);
        EXPECT(r2.ok, "apply ql-two");
        QSettings ql2(p.configDir + "/panel/quicklaunch-2.conf", QSettings::IniFormat);
        EXPECT(quicklaunchconfig::readLaunchers(ql2)
               == QStringList({QStringLiteral("/tmp/one.desktop"), QStringLiteral("/tmp/two.desktop")}),
               "launchers carried over to quicklaunch-2");
        EXPECT(r2.unusedInstanceFiles.contains(p.configDir + "/panel/quicklaunch-1.conf"),
               "moved quicklaunch-1.conf queued for cleanup");
    }

    // 3. Ready-made (built-in, partial) profile: keeps user settings for shared applet types, protected from edits.
    {
        QTemporaryDir sub;
        EXPECT(sub.isValid(), "sub temp dir valid");
        const desktopprofiles::Paths p = makePaths(sub);

        writeFile(p.configDir + "/Forest.conf",
            "[General]\nversion=0.17.0\ntheme=Circle-Light\naccent_color=#e62d42\nicon_theme=Papirus-Light\n");
        writeFile(p.configDir + "/Taskbar.conf",
            "[General]\ngrouped=false\nshowpreviews=false\n\n[pins]\n1\\app=term.desktop\nsize=1\n");
        writeFile(p.configDir + "/Panel.conf",
            "[General]\npanels=panel-1\n\n[panel-1]\nposition=Bottom\n"
            "applets\\1\\name=clock\napplets\\1\\id=clock-1\napplets\\size=1\n");
        writeFile(p.configDir + "/panel/clock-1.conf", "[General]\nuse24hour=true\n");

        writeFile(p.systemProfilesDir + "/dock/profile.conf",
            "[Profile]\nname=Top Bar & Dock\ndescription=Ready-made layout\nversion=0.17.0\n\n"
            "[General]\ntheme=Round-Dark\n");
        writeFile(p.systemProfilesDir + "/dock/Taskbar.conf",
            "[General]\ngrouped=true\n");
        writeFile(p.systemProfilesDir + "/dock/Panel.conf",
            "[General]\npanels=panel-1\n\n[panel-1]\nposition=Top\n"
            "applets\\1\\name=clock\napplets\\1\\id=clock-2\n"
            "applets\\2\\name=taskbar\napplets\\2\\id=taskbar-1\napplets\\size=2\n");

        QString err;
        EXPECT(!desktopprofiles::updateProfile(QStringLiteral("dock"), &err, p), "built-in cannot be updated");
        EXPECT(!desktopprofiles::renameProfile(QStringLiteral("dock"), QStringLiteral("X"), {}, &err, p),
               "built-in cannot be renamed");
        EXPECT(!desktopprofiles::deleteProfile(QStringLiteral("dock"), &err, p), "built-in cannot be deleted");

        const auto res = desktopprofiles::applyFiles(QStringLiteral("dock"), true, p);
        EXPECT(res.ok, "apply ready-made profile");
        QSettings liveForest(p.configDir + "/Forest.conf", QSettings::IniFormat);
        EXPECT(liveForest.value("theme").toString() == "Round-Dark", "ready-made theme applied");
        EXPECT(liveForest.value("accent_color").toString() == "#e62d42", "omitted accent left alone");
        EXPECT(liveForest.value("icon_theme").toString() == "Papirus-Light", "omitted icon_theme left alone");

        QSettings liveTaskbar(p.configDir + "/Taskbar.conf", QSettings::IniFormat);
        EXPECT(liveTaskbar.value("grouped").toBool(), "ready-made taskbar grouped applied");
        EXPECT(!liveTaskbar.value("showpreviews", true).toBool(), "omitted taskbar key left alone");
        EXPECT(taskbarconfig::readPins(liveTaskbar) == QStringList{QStringLiteral("term.desktop")}, "pins kept");

        QSettings liveClock2(p.configDir + "/panel/clock-2.conf", QSettings::IniFormat);
        EXPECT(liveClock2.value("use24hour").toBool(), "ready-made clock-2 inherited user's clock-1 settings");
        EXPECT(!desktopprofiles::isModified(QStringLiteral("dock"), p),
               "ready-made profile unmodified despite inherited user clock settings");
    }

    // 4. Upgrading an older profile (v0.15.0 -> v0.17.0) in a temporary copy without modifying source.
    {
        QTemporaryDir sub;
        EXPECT(sub.isValid(), "sub temp dir valid");
        const desktopprofiles::Paths p = makePaths(sub);

        const QString oldDir = p.userProfilesDir + "/legacy";
        writeFile(oldDir + "/profile.conf",
            "[Profile]\nname=Legacy Setup\nversion=0.11.0\nsnapshot=true\nincludes_wallpaper=true\n\n"
            "[General]\ntheme=Round-Dark\n\n"
            "[desktop]\nwallpapertype=Image\nwallpaper=/usr/share/wallpapers/forest/forest.jpg\nimagemode=1\n");
        writeFile(oldDir + "/Panel.conf",
            "[General]\nposition=Top\n\n"
            "[plugins]\n"
            "plug-0001\\path=/usr/lib/forest/panel/libwindowlist.so\n"
            "plug-0001\\enabled=true\n"
            "plug-0002\\path=/usr/lib/forest/panel/libclock.so\n"
            "plug-0002\\enabled=true\n");
        writeFile(oldDir + "/Window List.conf", "[General]\nshowthumbnails=false\n");
        writeFile(oldDir + "/Clock.conf", "[General]\nformat=HH:mm\n");

        const auto res = desktopprofiles::applyFiles(QStringLiteral("legacy"), false, p);
        EXPECT(res.ok, "apply legacy profile succeeded");

        // Source profile on disk was not mutated.
        QSettings srcConf(oldDir + "/profile.conf", QSettings::IniFormat);
        EXPECT(srcConf.value("Profile/version").toString() == "0.11.0", "source profile untouched");
        EXPECT(QFileInfo::exists(oldDir + "/Clock.conf"), "source Clock.conf untouched");

        // Upgraded settings applied to live config.
        QSettings liveForest(p.configDir + "/Forest.conf", QSettings::IniFormat);
        EXPECT(liveForest.value("desktop/wallpaper").toString() == "/usr/share/wallpapers/forest/forest.svg",
               "0.17.0 wallpaper upgrade ran on profile");
        EXPECT(liveForest.value("desktop/imagemode").toString() == "Fit",
               "0.11.1 imagemode upgrade ran on profile");

        QSettings livePanel(p.configDir + "/Panel.conf", QSettings::IniFormat);
        const auto panels = panelconfig::readPanels(livePanel);
        EXPECT(panels.size() == 1 && panels[0].edge == Qt::TopEdge, "0.16.0 panel group migration ran");
        QStringList names;
        for (const auto &a : panels[0].applets)
            names.append(a.name);
        EXPECT(names == QStringList({QStringLiteral("taskbar"), QStringLiteral("stretcher"), QStringLiteral("clock")}),
               "windowlist->taskbar, stretcher added, clock kept");

        QSettings liveTaskbar(p.configDir + "/Taskbar.conf", QSettings::IniFormat);
        EXPECT(!liveTaskbar.value("showpreviews", true).toBool(), "Window List -> Taskbar setting migrated");
        QSettings liveClock(p.configDir + "/panel/clock-1.conf", QSettings::IniFormat);
        EXPECT(liveClock.value("format").toString() == "HH:mm", "Clock.conf migrated to panel/clock-1.conf");
    }

    // 5. Missing theme and missing applets are skipped with warnings.
    {
        QTemporaryDir sub;
        EXPECT(sub.isValid(), "sub temp dir valid");
        const desktopprofiles::Paths p = makePaths(sub);

        writeFile(p.configDir + "/Forest.conf", "[General]\ntheme=Round-Light\n");
        writeFile(p.userProfilesDir + "/broken/profile.conf",
            "[Profile]\nname=Broken\nversion=0.17.0\nsnapshot=true\n\n[General]\ntheme=NoSuchTheme\n");
        writeFile(p.userProfilesDir + "/broken/Panel.conf",
            "[General]\npanels=panel-1\n\n[panel-1]\nposition=Bottom\n"
            "applets\\1\\name=clock\napplets\\1\\id=clock-1\n"
            "applets\\2\\name=ghostapplet\napplets\\2\\id=ghostapplet-1\n"
            "applets\\3\\name=stretcher\napplets\\3\\id=stretcher-1\napplets\\size=3\n");

        const auto res = desktopprofiles::applyFiles(QStringLiteral("broken"), false, p);
        EXPECT(res.ok, "apply with missing theme/applet still succeeds");
        EXPECT(res.missingTheme == "NoSuchTheme", "missing theme reported");
        EXPECT(res.missingApplets == QStringList{QStringLiteral("ghostapplet")}, "missing applet reported");
        EXPECT(res.warnings.size() == 2, "two warnings produced");

        QSettings liveForest(p.configDir + "/Forest.conf", QSettings::IniFormat);
        EXPECT(liveForest.value("theme").toString() == "Round-Light", "current theme kept when profile theme missing");

        QSettings livePanel(p.configDir + "/Panel.conf", QSettings::IniFormat);
        const auto panels = panelconfig::readPanels(livePanel);
        EXPECT(panels.size() == 1 && panels[0].applets.size() == 2, "missing applet omitted");
        EXPECT(panels[0].applets[0].name == "clock" && panels[0].applets[1].name == "stretcher",
               "available applets kept");
    }

    // 6. Selective user presets (includePanels/includeTheme/includeAccent/etc.) & empty-selection rejection.
    {
        QTemporaryDir sub;
        EXPECT(sub.isValid(), "selective temp dir valid");
        const desktopprofiles::Paths p = makePaths(sub);

        writeFile(p.configDir + "/Forest.conf",
            "[General]\nversion=0.17.0\ntheme=Round-Dark\naccent_color=#3584e4\nicon_theme=Papirus-Dark\nui_size=120\n");
        writeFile(p.configDir + "/Panel.conf",
            "[General]\npanels=panel-1\n\n[panel-1]\nposition=Top\n"
            "applets\\1\\name=clock\napplets\\1\\id=clock-1\napplets\\size=1\n");

        // Reject saving when no categories are selected.
        {
            desktopprofiles::SaveOptions emptyOpts;
            emptyOpts.name = QStringLiteral("Empty");
            emptyOpts.includePanels = false;
            emptyOpts.includeTheme = false;
            emptyOpts.includeAccent = false;
            emptyOpts.includeIconTheme = false;
            emptyOpts.includeUiSize = false;
            QString err;
            EXPECT(!desktopprofiles::saveCurrent(QStringLiteral("empty"), emptyOpts, &err, p),
                   "saving preset with nothing included fails");
        }

        // Save a panels-only preset.
        desktopprofiles::SaveOptions panelOnly;
        panelOnly.name = QStringLiteral("Top Only");
        panelOnly.includePanels = true;
        panelOnly.includeTheme = false;
        panelOnly.includeAccent = false;
        panelOnly.includeIconTheme = false;
        panelOnly.includeUiSize = false;
        QString err;
        EXPECT(desktopprofiles::saveCurrent(QStringLiteral("top-only"), panelOnly, &err, p),
               "save panels-only preset");
        const auto info = desktopprofiles::find(QStringLiteral("top-only"), p);
        EXPECT(info && info->includesPanels && !info->includesTheme && !info->includesAccent
               && !info->includesIconTheme && !info->includesUiSize,
               "panels-only metadata flags accurate");

        // Mutate theme & accent & panel position.
        {
            QSettings liveForest(p.configDir + "/Forest.conf", QSettings::IniFormat);
            liveForest.setValue("theme", "Circle-Light");
            liveForest.setValue("accent_color", "#e62d42");
            liveForest.setValue("ui_size", 140);
            liveForest.sync();
            EXPECT(!desktopprofiles::isModified(QStringLiteral("top-only"), p),
                   "theme/accent/ui_size changes do not mark panels-only preset modified");

            writeFile(p.configDir + "/Panel.conf",
                "[General]\npanels=panel-1\n\n[panel-1]\nposition=Bottom\n"
                "applets\\1\\name=clock\napplets\\1\\id=clock-1\napplets\\size=1\n");
            EXPECT(desktopprofiles::isModified(QStringLiteral("top-only"), p),
                   "panel change marks panels-only preset modified");
        }

        // Apply panels-only preset: restores Top panel while keeping Circle-Light / #e62d42 / 140%.
        const auto res = desktopprofiles::applyFiles(QStringLiteral("top-only"), true, p);
        EXPECT(res.ok && res.panelsChanged && !res.themeOrScaleChanged,
               "panels-only apply changes panels without theme/scale reload");
        QSettings liveForest(p.configDir + "/Forest.conf", QSettings::IniFormat);
        EXPECT(liveForest.value("theme").toString() == "Circle-Light", "theme untouched by panels-only preset");
        EXPECT(liveForest.value("accent_color").toString() == "#e62d42", "accent untouched");
        EXPECT(liveForest.value("ui_size").toInt() == 140, "ui_size untouched");
        QSettings livePanel(p.configDir + "/Panel.conf", QSettings::IniFormat);
        EXPECT(panelconfig::readPanels(livePanel).constFirst().edge == Qt::TopEdge, "panel restored to Top");
    }

    // 7. DesktopProfilesSettings (Appearance -> Presets) UI smoke test.
    {
        QTemporaryDir uiRoot;
        EXPECT(uiRoot.isValid(), "ui temp dir valid");
        const desktopprofiles::Paths uiPaths = makePaths(uiRoot);
        writeFile(uiPaths.configDir + "/Forest.conf",
            "[General]\nversion=0.17.0\ntheme=Round-Dark\nicon_theme=Papirus-Dark\n");
        writeFile(uiPaths.configDir + "/Panel.conf",
            "[General]\npanels=panel-1\n\n[panel-1]\nposition=Bottom\n"
            "applets\\1\\name=clock\napplets\\1\\id=clock-1\napplets\\size=1\n");

        DesktopProfilesSettings page(nullptr, uiPaths);
        EXPECT(page.get_settings_item()->path() == "appearance/presets", "settings page path is appearance/presets");
        page.get_settings_item()->notify_opened();

        auto findChildWidget = [&](const QString &name) -> QWidget * {
            for (settings_item *item : page.get_settings_item()->child_items()) {
                if (auto *w = dynamic_cast<settings_widget *>(item); w && w->widget()) {
                    if (w->widget()->objectName() == name)
                        return w->widget();
                    if (auto *found = w->widget()->findChild<QWidget *>(name))
                        return found;
                }
                if (auto *g = dynamic_cast<settings_widget_group *>(item)) {
                    for (settings_item *sub : g->child_items()) {
                        if (auto *sw = dynamic_cast<settings_widget *>(sub); sw && sw->widget()) {
                            if (sw->widget()->objectName() == name)
                                return sw->widget();
                            if (auto *found = sw->widget()->findChild<QWidget *>(name))
                                return found;
                        }
                    }
                }
            }
            return nullptr;
        };

        auto *presetList = qobject_cast<ListWidget *>(findChildWidget(QStringLiteral("presetList")));
        EXPECT(presetList != nullptr, "presetList widget created");
        EXPECT(presetList->count() == 1, "initially shows Current (unsaved) row");
        EXPECT(presetList->item(0)->checkState() == Qt::Checked, "Current (unsaved) checked");
        EXPECT(presetList->item(0)->data(Qt::UserRole + 4).toBool(), "row marked IsCurrentUnsaved");
        EXPECT(presetList->item(0)->data(Qt::UserRole + 7).toBool()
               && !presetList->item(0)->data(Qt::UserRole + 8).toBool(),
               "unsaved row has Save button and no Update button");

        desktopprofiles::SaveOptions opts;
        opts.name = QStringLiteral("Work");
        opts.description = QStringLiteral("Dual-panel work setup");
        EXPECT(desktopprofiles::saveCurrent(QStringLiteral("work"), opts, nullptr, uiPaths),
               "save Work preset in uiPaths");
        desktopprofiles::setActiveProfileId(QStringLiteral("work"), uiPaths);
        page.get_settings_item()->notify_opened();
        EXPECT(presetList->count() == 1, "Current (unsaved) hidden when active preset matches");
        EXPECT(presetList->item(0)->text() == "Work", "Work preset listed");
        EXPECT(presetList->item(0)->checkState() == Qt::Checked, "active preset radio checked");
        EXPECT(presetList->item(0)->data(Qt::UserRole + 1).toString() == "Dual-panel work setup",
               "inline description stored on preset item");
        EXPECT(presetList->item(0)->data(Qt::UserRole + 5).toBool()
               && presetList->item(0)->data(Qt::UserRole + 6).toBool(),
               "user preset allows inline rename and delete");

        QSettings liveForest(uiPaths.configDir + "/Forest.conf", QSettings::IniFormat);
        liveForest.setValue(QStringLiteral("theme"), QStringLiteral("Round-Light"));
        liveForest.sync();
        page.get_settings_item()->notify_opened();
        EXPECT(presetList->count() == 2, "Current (unsaved) row added when active preset is modified");
        EXPECT(presetList->item(0)->data(Qt::UserRole + 4).toBool()
               && presetList->item(0)->checkState() == Qt::Checked,
               "Current (unsaved) at top and checked");
        EXPECT(presetList->item(0)->data(Qt::UserRole + 7).toBool()
               && presetList->item(0)->data(Qt::UserRole + 8).toBool(),
               "modified row offers both Save and Update");
        EXPECT(presetList->item(1)->text() == "Work"
               && presetList->item(1)->checkState() == Qt::Unchecked,
               "modified Work preset unchecked");

        // Verify full UI order: Current (unsaved), custom presets, built-in presets, Previous setup.
        writeFile(uiPaths.systemProfilesDir + "/builtin-a/profile.conf",
            "[Profile]\nname=Built-in A\norder=10\nversion=0.17.0\n");
        writeFile(uiPaths.systemProfilesDir + "/builtin-a/Panel.conf",
            "[General]\npanels=panel-1\n\n[panel-1]\nposition=Top\n"
            "applets\\1\\name=clock\napplets\\1\\id=clock-1\napplets\\size=1\n");
        EXPECT(desktopprofiles::applyFiles(QStringLiteral("builtin-a"), true, uiPaths).ok,
               "apply builtin-a to create Previous setup");
        liveForest.setValue(QStringLiteral("theme"), QStringLiteral("Circle-Dark"));
        liveForest.sync();
        // Force a modified state against builtin-a by moving the panel to Bottom.
        writeFile(uiPaths.configDir + "/Panel.conf",
            "[General]\npanels=panel-1\n\n[panel-1]\nposition=Bottom\n"
            "applets\\1\\name=clock\napplets\\1\\id=clock-1\napplets\\size=1\n");
        page.get_settings_item()->notify_opened();
        EXPECT(presetList->count() == 4, "all four sections present");
        EXPECT(presetList->item(0)->data(Qt::UserRole + 4).toBool(), "row 0 is Current (unsaved)");
        EXPECT(presetList->item(1)->data(Qt::UserRole).toString() == "work", "row 1 is custom preset");
        EXPECT(presetList->item(2)->data(Qt::UserRole).toString() == "builtin-a", "row 2 is built-in preset");
        EXPECT(presetList->item(3)->data(Qt::UserRole).toString() == "previous", "row 3 is Previous setup");
    }

    // 8. Shipped ready-made profiles under usr/share/forest/profiles/.
    {
        QTemporaryDir sub;
        EXPECT(sub.isValid(), "shipped profiles temp dir valid");
        desktopprofiles::Paths p = makePaths(sub);
        p.systemProfilesDir = QStringLiteral(TEST_PROFILES_DIR);

        // Create stubs for every panel plugin in the source tree.
        const QDir pluginsDir(QStringLiteral(FOREST_SOURCE_DIR "/panel/panel-plugins"));
        const QStringList pluginNames = pluginsDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        EXPECT(!pluginNames.isEmpty(), "panel plugin dirs found");
        for (const QString &name : pluginNames)
            createDummyApplet(p.appletDir, name);

        const QList<desktopprofiles::ProfileInfo> shipped = desktopprofiles::list(p);
        QStringList shippedIds;
        for (const auto &info : shipped)
            shippedIds.append(info.id);
        const QStringList expectedIds = {
            QStringLiteral("default"),
            QStringLiteral("top-bar-and-dock"),
            QStringLiteral("top-bar-and-side-dock"),
            QStringLiteral("centered-bottom-bar"),
            QStringLiteral("classic-dual-panel"),
            QStringLiteral("minimal"),
        };
        EXPECT(shippedIds == expectedIds, "shipped ready-made profiles listed in expected order");

        // Spot-check key layout traits of Dock and Side Dock presets.
        {
            QSettings dockPanel(QStringLiteral(TEST_PROFILES_DIR "/top-bar-and-dock/Panel.conf"), QSettings::IniFormat);
            EXPECT(dockPanel.value("panel-2/autohide").toBool(), "Top Bar & Dock bottom dock autohides");

            QSettings sidePanel(QStringLiteral(TEST_PROFILES_DIR "/top-bar-and-side-dock/Panel.conf"),
                                QSettings::IniFormat);
            const auto panels = panelconfig::readPanels(sidePanel);
            EXPECT(panels.size() == 2 && panels[1].applets.size() == 3
                   && panels[1].applets[0].name == "mainmenu"
                   && panels[1].applets[1].name == "separator"
                   && panels[1].applets[2].name == "taskbar",
                   "Top Bar & Side Dock puts mainmenu + separator + taskbar at top of left dock");
        }

        // Verify metadata and layout-only scope.
        for (const auto &info : shipped) {
            EXPECT(info.builtin && !info.isSnapshot && !info.isPrevious, "shipped profile flags");
            EXPECT(!info.name.isEmpty() && !info.description.isEmpty(), "shipped profile name and description");
            EXPECT(info.includesPanels && info.panelCount >= 1, "shipped profile includes panels");
            EXPECT(!info.includesTheme && !info.includesAccent && !info.includesIconTheme
                   && !info.includesUiSize && !info.includesFonts && !info.includesWallpaper,
                   "shipped profile is layout-only");

            // Every panel edge is unique and every applet ID is unique within the profile.
            QSettings panelConf(info.dirPath + QStringLiteral("/Panel.conf"), QSettings::IniFormat);
            const QList<panelconfig::PanelEntry> panels = panelconfig::readPanels(panelConf);
            EXPECT(panels.size() == info.panelCount, "shipped panel count matches");
            QSet<int> usedEdges;
            QSet<QString> usedIds;
            for (const auto &panel : panels) {
                EXPECT(panel.edge.has_value(), "shipped panel has edge");
                EXPECT(!usedEdges.contains(int(*panel.edge)), "shipped panel edges unique");
                usedEdges.insert(int(*panel.edge));
                for (const auto &a : panel.applets) {
                    EXPECT(!usedIds.contains(a.id), "shipped applet IDs unique");
                    usedIds.insert(a.id);
                }
            }
        }

        // Verify "default" matches etc/forest/Panel.conf and etc/forest/Taskbar.conf.
        {
            QFile::copy(QStringLiteral(FOREST_SOURCE_DIR "/etc/forest/Panel.conf"),
                        p.configDir + QStringLiteral("/Panel.conf"));
            QFile::copy(QStringLiteral(FOREST_SOURCE_DIR "/etc/forest/Taskbar.conf"),
                        p.configDir + QStringLiteral("/Taskbar.conf"));
            EXPECT(!desktopprofiles::isModified(QStringLiteral("default"), p),
                   "stock etc/forest Panel.conf + Taskbar.conf matches Default preset");
        }

        // Set up user appearance/pins/clock settings and apply every shipped profile in sequence.
        writeFile(p.configDir + "/Forest.conf",
            "[General]\nversion=0.17.0\ntheme=Circle-Light\naccent_color=#e62d42\n"
            "icon_theme=Papirus-Light\nui_size=125\nui_text_size=110\n\n"
            "[fonts]\nui_family=Inter\nui_size=11\n\n"
            "[desktop]\nwallpapertype=SolidColor\nwallpapercolor=#ff223344\n");
        writeFile(p.configDir + "/panel/clock-1.conf", "[General]\n12hour=false\nshowseconds=true\n");

        for (const QString &id : expectedIds) {
            const auto res = desktopprofiles::applyFiles(id, true, p);
            EXPECT(res.ok, "apply shipped profile succeeded");
            EXPECT(res.warnings.isEmpty(), "apply shipped profile had no warnings");
            EXPECT(!res.themeOrScaleChanged && !res.iconThemeChanged
                   && !res.fontsChanged && !res.wallpaperChanged,
                   "layout-only shipped profile did not touch appearance");
            EXPECT(!desktopprofiles::isModified(id, p), "shipped profile unmodified right after apply");

            QSettings liveForest(p.configDir + "/Forest.conf", QSettings::IniFormat);
            EXPECT(liveForest.value("theme").toString() == "Circle-Light", "theme preserved");
            EXPECT(liveForest.value("accent_color").toString() == "#e62d42", "accent preserved");
            EXPECT(liveForest.value("icon_theme").toString() == "Papirus-Light", "icon theme preserved");
            EXPECT(liveForest.value("ui_size").toInt() == 125, "ui_size preserved");

            QSettings liveTaskbar(p.configDir + "/Taskbar.conf", QSettings::IniFormat);
            EXPECT(taskbarconfig::readPins(liveTaskbar)
                   == QStringList({QStringLiteral("forest-settings.desktop"), QStringLiteral("qterminal.desktop")}),
                   "taskbar pins preserved across shipped profile switches");

            QSettings liveClock(p.configDir + "/panel/clock-1.conf", QSettings::IniFormat);
            EXPECT(!liveClock.value("12hour", true).toBool() && liveClock.value("showseconds", false).toBool(),
                   "user clock settings preserved across shipped profile switches");
        }
    }

    return foresttest::finish("desktop_profiles");
}
