// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"

#include "appindex.h"
#include "appusage.h"
#include "execcommand.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

namespace {

void writeEntry(const QString &path, const QByteArray &name, const QByteArray &extra = {},
                const QByteArray &exec = "true")
{
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    EXPECT(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "desktop file writable");
    file.write("[Desktop Entry]\nType=Application\nName=" + name + "\nExec=" + exec + '\n' + extra);
}

// Runs the event loop until changed() fires; false on timeout.
bool waitForChange(AppIndex &index, int timeoutMs = 3000)
{
    bool fired = false;
    const auto connection = QObject::connect(&index, &AppIndex::changed, [&fired] { fired = true; });
    QElapsedTimer timer;
    timer.start();
    while (!fired && timer.elapsed() < timeoutMs)
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
    QObject::disconnect(connection);
    return fired;
}

void testCommandName()
{
    const auto name = [](const QStringList &args) { return appindex::commandName(args); };
    EXPECT(name({"/usr/bin/kate", "-b"}) == "kate", "plain command");
    EXPECT(name({"env", "-u", "FOO", "BAR=1", "--ignore-environment", "gimp"}) == "gimp", "env unwrapped");
    EXPECT(name({"env", "-S", "A=b code --new"}) == "code", "env -S unwrapped");
    EXPECT(name({"sh", "-c", "exec /opt/app/run --x"}) == "run", "sh -c unwrapped");
    EXPECT(name({"/bin/bash", "-lc", "env A=1 foo"}) == "foo", "nested wrappers");
    EXPECT(name({"sh", "/opt/idea.sh"}) == "idea.sh", "shell script");
    EXPECT(name({"/usr/bin/flatpak", "run", "--branch=stable", "--command=/app/bin/firefox", "org.mozilla.firefox"})
               == "firefox", "flatpak --command");
    EXPECT(name({"flatpak", "run", "--arch=x86_64", "org.kde.kate", "@@u"}) == "kate", "flatpak app id");
    EXPECT(name({"snap", "run", "spotify"}) == "spotify", "snap run");
    EXPECT(name({"/snap/bin/spotify"}) == "spotify", "/snap/bin");
    EXPECT(name({"/x/MuseScore-Studio-4.7.7.261109195-x86_64.AppImage"}) == "MuseScore-Studio", "AppImage version, arch");
    EXPECT(name({"rotki-linux_x86_64-v1.44.3.AppImage"}) == "rotki", "AppImage os, arch, version");
    EXPECT(name({"gimp-3.2"}) == "gimp-3.2", "only AppImages lose suffixes");
    EXPECT(name({}).isEmpty() && name({"env"}).isEmpty() && name({"sh", "-c"}).isEmpty()
               && name({"flatpak", "run"}).isEmpty() && name({"env", "-u"}).isEmpty(), "truncated commands");
}

void testPrecedence()
{
    QTemporaryDir tmp;
    const QString user = tmp.filePath("user");
    const QString system = tmp.filePath("system");
    writeEntry(system + "/hidden.desktop", "Hidden");
    writeEntry(user + "/hidden.desktop", "Hidden", "Hidden=true\n");
    writeEntry(system + "/both.desktop", "System copy");
    writeEntry(user + "/both.desktop", "User copy");
    writeEntry(system + "/nodisplay.desktop", "No display");
    writeEntry(user + "/nodisplay.desktop", "No display", "NoDisplay=true\n");
    writeEntry(system + "/kde/sub.desktop", "A sub");
    writeEntry(user + "/kde-sub.desktop", "A sub override");
    writeEntry(system + "/other.desktop", "Other DE", "OnlyShowIn=GNOME;\n");
    QFile::link(system, system + "/loop");

    AppIndex index({user, system, system + "/"});
    EXPECT(index.apps().size() == 4, "one entry per desktop ID");
    EXPECT(!index.app("hidden.desktop"), "user Hidden=true hides the system entry");
    EXPECT(index.app("both.desktop") && index.app("both.desktop")->name == "User copy", "user copy wins");
    EXPECT(index.app("nodisplay.desktop") && !index.app("nodisplay.desktop")->visible, "user NoDisplay wins");
    EXPECT(index.app("kde-sub.desktop") && index.app("kde-sub.desktop")->name == "A sub override",
           "subdirectory becomes an ID prefix");
    EXPECT(index.app("other.desktop") && !index.app("other.desktop")->visible, "OnlyShowIn kept but not visible");
    EXPECT(index.apps().first().id == "kde-sub.desktop", "sorted by name");
}

void testAppIdMatching()
{
    QTemporaryDir tmp;
    const QString dir = tmp.path();
    writeEntry(dir + "/org.kde.kate.desktop", "Kate");
    writeEntry(dir + "/gimp.desktop", "GIMP");
    writeEntry(dir + "/org.telegram.desktop.desktop", "Telegram");
    writeEntry(dir + "/code.desktop", "Code", "StartupWMClass=com.microsoft.VSCode\n");
    writeEntry(dir + "/spawn.desktop", "Spawn (system)", "NoDisplay=true\n");
    writeEntry(dir + "/spawn-user.desktop", "Spawn", "StartupWMClass=spawn\n");
    writeEntry(dir + "/hiddenapp.desktop", "Hidden app", "NoDisplay=true\n");
    writeEntry(dir + "/calc.desktop", "Calc", {}, "office --calc");
    writeEntry(dir + "/writer.desktop", "Writer", {}, "office --writer");
    writeEntry(dir + "/musescore4.desktop", "MuseScore", {}, "/x/MuseScore-Studio-4.7-x86_64.AppImage");
    writeEntry(dir + "/org.a.player.desktop", "Player A");
    writeEntry(dir + "/org.b.player.desktop", "Player B");

    AppIndex index({dir});
    EXPECT(index.findDesktopId("org.kde.kate") == "org.kde.kate.desktop", "exact ID");
    EXPECT(index.findDesktopId("ORG.kde.Kate.desktop") == "org.kde.kate.desktop", "suffix and case ignored");
    EXPECT(index.findDesktopId("org.telegram.desktop") == "org.telegram.desktop.desktop", "ID ending in .desktop");
    EXPECT(index.findDesktopId("com.microsoft.vscode") == "code.desktop", "StartupWMClass");
    EXPECT(index.findDesktopId("spawn") == "spawn-user.desktop", "visible WM class beats NoDisplay ID");
    EXPECT(index.findDesktopId("hiddenapp") == "hiddenapp.desktop", "NoDisplay used as a last resort");
    EXPECT(index.findDesktopId("kate") == "org.kde.kate.desktop", "bare name to reverse DNS");
    EXPECT(index.findDesktopId("org.gimp.GIMP") == "gimp.desktop", "reverse DNS to bare name");
    EXPECT(index.findDesktopId("player").isEmpty(), "ambiguous name rejected");
    EXPECT(index.findDesktopId("musescore-studio") == "musescore4.desktop", "command name");
    EXPECT(index.findDesktopId("office").isEmpty(), "ambiguous command rejected");
    EXPECT(index.findDesktopId("").isEmpty() && index.findDesktopId(".desktop").isEmpty(), "empty app_id");
}

void testDuplicateNames()
{
    QTemporaryDir tmp;
    const QString dir = tmp.path();
    const auto label = [](AppIndex &index, const char *id) { return index.app(id)->label; };
    writeEntry(dir + "/firefox.desktop", "Firefox", "GenericName=Browser\n");
    writeEntry(dir + "/org.firefox.desktop", "FireFox", "GenericName=Browser\nX-Flatpak=org.firefox\n");
    writeEntry(dir + "/view.desktop", "Viewer", "GenericName=Images\n");
    writeEntry(dir + "/view2.desktop", "Viewer", "GenericName=Documents\n");
    writeEntry(dir + "/run1.desktop", "Run", {}, "one");
    writeEntry(dir + "/run2.desktop", "Run", {}, "two");
    writeEntry(dir + "/same1.desktop", "Same");
    writeEntry(dir + "/same2.desktop", "Same");
    writeEntry(dir + "/alone.desktop", "Alone", "GenericName=Unneeded\n");
    writeEntry(dir + "/alone-hidden.desktop", "Alone", "NoDisplay=true\n");

    AppIndex index({dir});
    EXPECT(label(index, "firefox.desktop").isEmpty() && label(index, "org.firefox.desktop") == "Flatpak", "by origin");
    EXPECT(label(index, "view.desktop") == "Images" && label(index, "view2.desktop") == "Documents", "by generic name");
    EXPECT(label(index, "run1.desktop") == "one" && label(index, "run2.desktop") == "two", "by command");
    EXPECT(label(index, "same1.desktop") == "same1" && label(index, "same2.desktop") == "same2", "by desktop ID");
    EXPECT(label(index, "alone.desktop").isEmpty(), "hidden namesake doesn't count");
}

void testUsage()
{
    QTemporaryDir tmp;
    const QString path = tmp.filePath("state/app-usage");
    const QDateTime start = QDateTime::fromSecsSinceEpoch(1'800'000'000);
    {
        AppUsage usage(path);
        EXPECT(usage.rank("none") < -1e300, "unused app ranks last");
        for (int i = 0; i < 5; ++i)
            usage.recordLaunch("often", start);
        usage.recordLaunch("once", start.addDays(1));
        EXPECT(usage.rank("often") > usage.rank("once"), "frequent beats slightly newer");
        usage.recordLaunch("recent", start.addDays(60));
        EXPECT(usage.rank("recent") > usage.rank("often"), "recent beats long unused");
        usage.setScore("half", 2, start);
        usage.setScore("whole", 1, start.addDays(14));
        EXPECT(qAbs(usage.rank("half") - usage.rank("whole")) < 1e-6, "two-week half-life");
        usage.recordLaunch("recent", start); // clock went back
        EXPECT(usage.rank("recent") > usage.rank("once"), "clock change tolerated");
    }
    AppUsage saved(path);
    EXPECT(saved.contains("often") && saved.rank("often") > saved.rank("once"), "saved and loaded");
    saved.prune({"often"}, start.addDays(62));
    EXPECT(saved.contains("often") && !saved.contains("once"), "old uninstalled app forgotten");
    saved.recordLaunch("new", start.addDays(61));
    saved.prune({}, start.addDays(62));
    EXPECT(saved.contains("new"), "recently used app kept though missing");

    QFile broken(tmp.filePath("broken"));
    EXPECT(broken.open(QIODevice::WriteOnly), "broken file writable");
    broken.write(R"({"a": 1, "b": {"score": -1}, "c": {"score": "x"}, "d")");
    broken.close();
    AppUsage recovered(broken.fileName());
    EXPECT(!recovered.contains("a") && !recovered.contains("b"), "corrupt file ignored");
}

void testWatching()
{
    QTemporaryDir tmp;
    const QString dir = tmp.filePath("apps");
    const QString missing = tmp.filePath("later/share/applications");
    writeEntry(dir + "/one.desktop", "One");

    AppIndex index({dir, missing});
    EXPECT(index.apps().size() == 1, "initial load");

    writeEntry(dir + "/two.desktop", "Two");
    EXPECT(waitForChange(index) && index.app("two.desktop"), "added file noticed");

    writeEntry(dir + "/one.desktop", "Edited");
    EXPECT(waitForChange(index) && index.app("one.desktop")->name == "Edited", "in-place edit noticed");

    writeEntry(tmp.filePath("new"), "Replaced");
    EXPECT(std::rename(qPrintable(tmp.filePath("new")), qPrintable(dir + "/one.desktop")) == 0, "rename");
    EXPECT(waitForChange(index) && index.app("one.desktop")->name == "Replaced", "atomic replace noticed");
    writeEntry(dir + "/one.desktop", "Again");
    EXPECT(waitForChange(index) && index.app("one.desktop")->name == "Again", "edit after replace noticed");

    writeEntry(dir + "/sub/three.desktop", "Three");
    EXPECT(waitForChange(index) && index.app("sub-three.desktop"), "new subdirectory noticed");
    writeEntry(dir + "/sub/four.desktop", "Four");
    EXPECT(waitForChange(index) && index.app("sub-four.desktop"), "file in subdirectory noticed");

    writeEntry(tmp.filePath("unrelated"), "Unrelated");
    EXPECT(!waitForChange(index, 600), "unrelated change beside a missing dir ignored");
    writeEntry(missing + "/five.desktop", "Five");
    EXPECT(waitForChange(index) && index.app("five.desktop"), "missing dir picked up once created");

    QFile::remove(dir + "/two.desktop");
    EXPECT(waitForChange(index) && !index.app("two.desktop"), "removed file noticed");
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    testCommandName();
    testPrecedence();
    testAppIdMatching();
    testDuplicateNames();
    testUsage();
    testWatching();
    return foresttest::finish("appindex");
}
