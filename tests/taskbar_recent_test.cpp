// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbar_fakes.h"
#include "test.h"

#include "recentfiles.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QTemporaryDir>

namespace {

struct Fixture
{
    QTemporaryDir tmp;
    RecentFiles recent;

    Fixture() { qputenv("XDG_DATA_HOME", tmp.path().toUtf8()); }

    QString file(const QString &name) const
    {
        const QString path = tmp.filePath(name);
        writeFile(path);
        return path;
    }

    void write(const QByteArray &data) const { writeFile(tmp.filePath("recently-used.xbel"), data); }

    XdgDesktopFile app(const QString &id, const QByteArray &exec, const QByteArray &extra = {}) const
    {
        writeEntry(tmp.filePath("applications/" + id + ".desktop"), extra, exec);
        XdgDesktopFile desktop;
        EXPECT(desktop.load(tmp.filePath("applications/" + id + ".desktop")), "desktop file loads");
        return desktop;
    }
};

void testMatching()
{
    Fixture f;
    // writeEntry() names the app after the file.
    const XdgDesktopFile editor = f.app("org.example.Editor", "env A=1 /usr/bin/edit %U", "Name[de]=Schreiber\n");
    QByteArray bookmarks;
    QStringList expected;
    int day = 20;
    const auto add = [&](const QString &name, const QString &exec, bool matches) {
        const QString path = f.file(QString::number(day));
        bookmarks += bookmark(href(path), day--, name, exec);
        if (matches)
            expected << path;
    };
    add("x", "'edit %u'", true);
    add("x", "'/opt/bin/edit %u'", true);
    add("x", "edit %u", true);
    add("x", "''\\''/opt/My Apps/edit'\\'' %u'", true);
    add("x", "'org.example.Editor %u'", true);
    add("ORG.EXAMPLE.EDITOR", "'gio open %u'", true);
    add("x", "'gio open %u'", false);
    add("x", "'editor %u'", false);
    add("", "''", false);
    f.write(xbel(bookmarks));
    EXPECT(f.recent.filesFor(editor) == expected, "matched by command, ID or name");

    const XdgDesktopFile localized = f.app("other", "other %f", "Name=Plain Name\n");
    const QString path = f.file("named");
    f.write(xbel(bookmark(href(path), 1, "plain name", "'gio open %u'")));
    EXPECT(f.recent.filesFor(localized) == QStringList{path}, "matched by Name");

    f.write(xbel(bookmark(href(path), 1, "other", "'other %u'")));
    EXPECT(f.recent.filesFor(f.app("other", "other")).isEmpty(), "nothing for an app that takes no file");
}

void testSelection()
{
    Fixture f;
    const XdgDesktopFile app = f.app("app", "app %F");
    const auto entry = [](const QString &url, int day, const QByteArray &extra = {}) {
        return bookmark(url, day, "app", "'app %u'", extra);
    };
    const QString odd = f.file("sp ace #?% ü.txt");
    const QString secret = f.file("secret");
    QByteArray bookmarks = entry(href(odd), 28) + entry(href(secret), 27, "<bookmark:private/>")
        + entry(href(f.tmp.filePath("gone")), 26) + entry("sftp://host" + f.file("remote"), 25)
        + entry("file://elsewhere" + f.file("host"), 24) + entry("relative", 23);
    QStringList expected{odd};
    for (int day = 1; day <= 12; ++day) { // oldest first in the file
        const QString path = f.file(QString::number(day));
        bookmarks += entry(href(path), day);
        if (day > 3)
            expected.insert(1, path);
    }
    f.write(xbel(bookmarks));
    EXPECT(f.recent.filesFor(app) == expected, "newest first, at most 10, local, existing and not private");

    const QString visited = f.file("visited");
    QByteArray later = entry(href(visited), 2);
    later.replace("visited=\"2026-01-02", "visited=\"2026-01-30");
    f.write(xbel(bookmarks + later));
    EXPECT(f.recent.filesFor(app).value(0) == visited, "visited counts, and a changed file is reread");
}

void testBadFiles()
{
    Fixture f;
    const XdgDesktopFile app = f.app("app", "app %u");
    EXPECT(f.recent.filesFor(app).isEmpty(), "missing file");
    const QString path = f.file("kept");
    const QByteArray good = xbel(bookmark(href(path), 1, "app", "'app %u'"));
    for (const QByteArray &data : {QByteArray(), QByteArray("not xml"), QByteArray("<xbel><bookmark"),
                                   QByteArray("<a></b>"), QByteArray(1024, '\0')}) {
        f.write(data);
        EXPECT(f.recent.filesFor(app).isEmpty(), "malformed file");
    }
    f.write(good.chopped(8) + "<bookmark href=\"file:///x\"><broken");
    EXPECT(f.recent.filesFor(app) == QStringList{path}, "entries before an error are kept");
    QFile::remove(f.tmp.filePath("recently-used.xbel"));
    EXPECT(f.recent.filesFor(app).isEmpty(), "removed file is forgotten");

    QByteArray many;
    for (int i = 0; i < 8000; ++i)
        many += bookmark(href(f.tmp.filePath(QString("none%1").arg(i))), 1, "Other App", "'other %u'");
    f.write(xbel(many + bookmark(href(path), 2, "app", "'app %u'")));
    QElapsedTimer timer;
    timer.start();
    EXPECT(f.recent.filesFor(app) == QStringList{path}, "big file");
    const qint64 first = timer.restart();
    f.recent.filesFor(app);
    std::printf("%lld bytes: %lld ms, cached %lld ms\n",
                static_cast<long long>(QFileInfo(f.tmp.filePath("recently-used.xbel")).size()),
                static_cast<long long>(first), static_cast<long long>(timer.elapsed()));
}

void testLaunchArgument()
{
    Fixture f;
    const XdgDesktopFile files = f.app("files", "app %f");
    const XdgDesktopFile urls = f.app("urls", "app --new %U");
    const XdgDesktopFile dbus = f.app("org.example.Dbus", "app %U", "DBusActivatable=true\n");
    const QString plain = "/tmp/a b#%.txt";
    EXPECT(RecentFiles::launchArgument(files, plain) == plain, "a path");
    EXPECT(files.expandExecString({plain}) == QStringList({"app", plain}), "passed as is for %f");
    EXPECT(urls.expandExecString({plain}) == QStringList({"app", "--new", plain}), "and for %U");
    for (const QString &path : {QString("/tmp/backup.txt~"), QString("/tmp/$HOME/~/ü %41")}) {
        const QString argument = RecentFiles::launchArgument(urls, path);
        EXPECT(urls.expandExecString({argument}) == QStringList({"app", "--new", path}),
               "~ and $ survive libqtxdg's expansion");
    }
    EXPECT(RecentFiles::launchArgument(dbus, plain) == "file:///tmp/a%20b%23%25.txt", "D-Bus gets a URI");
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("HOME", home.path().toUtf8());
    QCoreApplication app(argc, argv);

    testMatching();
    testSelection();
    testBadFiles();
    testLaunchArgument();
    return foresttest::finish("taskbar_recent_test");
}
