// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"

#include "panelhost.h"
#include "panelbutton.h"
#include "panelconfig.h"
#include "quicklaunchconfig.h"

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>

namespace {

void writePanel(const QList<panelconfig::PluginEntry> &applets)
{
    QSettings settings("Forest", "Panel");
    settings.setValue("panels", "panel-1");
    panelconfig::writeApplets(settings, "panel-1", applets);
}

int shownApplets(const Panel &host)
{
    const QLayout *layout = host.findChild<QFrame *>("panel")->layout();
    int count = 0;
    for (int i = 0; i < layout->count(); ++i)
        count += layout->itemAt(i)->widget() != nullptr;
    return count;
}

void addIcon(const QString &path)
{
    QDir().mkpath(QFileInfo(path).path());
    QImage image(48, 48, QImage::Format_ARGB32);
    image.fill(Qt::red);
    EXPECT(image.save(path), "icon saved");
}

QString addLauncher(const QString &dir, const QString &icon)
{
    const QString path = dir + '/' + icon + ".desktop";
    QFile file(path);
    EXPECT(file.open(QIODevice::WriteOnly), "desktop file writable");
    file.write("[Desktop Entry]\nType=Application\nName=Test\nExec=true\nIcon=" + icon.toUtf8() + '\n');
    return path;
}

bool showsIcon(const Panel &host, const QString &name)
{
    // Not findChildren<panelbutton *>(): each module has its own copy of the class.
    for (QFrame *button : host.findChildren<QFrame *>("panelButton")) {
        const QIcon icon = static_cast<panelbutton *>(button)->icon();
        if (icon.name() == name && !icon.availableSizes().isEmpty())
            return true;
    }
    return false;
}

bool waitForIcon(const Panel &host, const QString &name)
{
    QElapsedTimer timer;
    timer.start();
    while (!showsIcon(host, name) && timer.elapsed() < 5000)
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
    return showsIcon(host, name);
}

void testNewIcons(const QTemporaryDir &home)
{
    const QString icons = home.filePath("data/icons");
    {
        QSettings settings("Forest", panelconfig::instanceSettings("quicklaunch-1"));
        quicklaunchconfig::writeLaunchers(settings, {addLauncher(home.path(), "zztoplevel"),
            addLauncher(home.path(), "zzthemed"), addLauncher(home.path(), "zznewdir")});
    }
    writePanel({{"quicklaunch", "quicklaunch-1"}});

    // A loaded icon cache hides new icons from libqtxdg.
    const QString updater = QStandardPaths::findExecutable("gtk-update-icon-cache");
    if (!updater.isEmpty()) {
        QThread::msleep(20);
        EXPECT(QProcess::execute(updater, {"-f", "-t", "-q", icons + "/hicolor"}) == 0, "icon cache written");
        QThread::msleep(20);
    }

    PanelHost shell;
    shell.setupPlug();
    const Panel &host = *shell.panels().first();
    EXPECT(!showsIcon(host, "zzthemed"), "icon missing at first");
    addIcon(icons + "/hicolor/48x48/apps/zzthemed.png");
    EXPECT(waitForIcon(host, "zzthemed"), "icon added to hicolor shows up");
    addIcon(icons + "/hicolor/64x64/apps/zznewdir.png");
    EXPECT(waitForIcon(host, "zznewdir"), "icon added in a new directory shows up");
    addIcon(icons + "/zztoplevel.png");
    EXPECT(waitForIcon(host, ""), "icon added outside a theme shows up"); // these have no name
}

QList<QWidget *> widgets(const Panel *panel)
{
    const QLayout *layout = panel->findChild<QFrame *>("panel")->layout();
    QList<QWidget *> list;
    for (int i = 0; i < layout->count(); ++i) {
        if (QWidget *widget = layout->itemAt(i)->widget())
            list.append(widget);
    }
    return list;
}

void testReload()
{
    using Edges = QList<Qt::Edge>;
    PanelHost host;
    const auto edges = [&] {
        Edges list;
        for (const Panel *panel : host.panels())
            list.append(panel->edge());
        return list;
    };
    writePanel({{"clock", "clock-1"}, {"separator", "separator-1"}, {"systray", "systray-1"}});
    host.setupPlug();
    const QPointer<Panel> first = host.panels().value(0);
    const QList<QWidget *> before = widgets(first);
    EXPECT(before.size() == 3 && edges() == Edges{Qt::BottomEdge}, "one panel");

    // Reordered, with one added: the rest are the same widgets.
    writePanel({{"systray", "systray-1"}, {"clock", "clock-2"}, {"clock", "clock-1"}, {"separator", "separator-1"}});
    host.reload();
    QList<QWidget *> after = widgets(first);
    EXPECT(host.panels() == QList<Panel *>{first} && after.size() == 4 && after[0] == before[2]
           && after[2] == before[0] && after[3] == before[1], "unchanged applets kept and reordered");

    // A second panel, taking an applet along.
    QSettings settings("Forest", "Panel");
    const QString second = panelconfig::addPanel(settings);
    settings.sync();
    host.reload();
    EXPECT(second == "panel-2" && edges() == Edges({Qt::BottomEdge, Qt::TopEdge}), "added on the free edge");
    EXPECT(widgets(host.panels().value(1)).isEmpty() && host.panels().value(1)->window()->height() > 0, "empty panel has a size");
    const QPointer<QWidget> clock = after[2];
    const QPointer<QWidget> tray = after[0];
    panelconfig::writeApplets(settings, "panel-1", {{"clock", "clock-1"}});
    panelconfig::writeApplets(settings, "panel-2", {{"systray", "systray-1"}, {"systray", "systray-2"}});
    settings.sync();
    host.reload();
    EXPECT(widgets(first) == QList<QWidget *>{clock} && !tray && widgets(host.panels().value(1)).size() == 1, "applet moved");
    panelconfig::writeApplets(settings, "panel-1", {{"clock", "clock-1"}, {"systray", "systray-2"}});
    settings.sync();
    host.reload();
    EXPECT(widgets(first).size() == 2 && widgets(host.panels().value(1)).isEmpty(), "single applets limited across panels");

    // Swapping, with a hidden panel, keeps both windows.
    settings.setValue("panel-2/autohide", true);
    panelconfig::moveToEdge(settings, "panel-1", Qt::TopEdge);
    settings.sync();
    const QPointer<Panel> other = host.panels().value(1);
    host.reload();
    EXPECT(edges() == Edges({Qt::TopEdge, Qt::BottomEdge}) && host.panels() == QList<Panel *>({first, other}), "swapped");

    // Hand-edited: two on one edge, and more panels than edges.
    settings.setValue("panel-2/position", "Top");
    settings.setValue("panel-3/position", "Top");
    settings.setValue("panels", QStringList{"panel-1", "panel-2", "panel-3"});
    settings.sync();
    host.reload();
    EXPECT(edges() == Edges({Qt::TopEdge, Qt::BottomEdge}), "later panel moved to the free edge, or skipped");

    settings.setValue("panels", "panel-2");
    settings.sync();
    host.reload();
    EXPECT(!first && host.panels() == QList<Panel *>{other}, "panel removed");
    settings.clear();
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:");
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    qputenv("XDG_DATA_HOME", home.filePath("data").toUtf8());
    qputenv("QT_QPA_PLATFORMTHEME", "forest"); // provides the icon search paths
    qputenv("QT_PLUGIN_PATH", FOREST_LIB_DIR);
    addIcon(home.filePath("data/icons/hicolor/48x48/apps/zzexisting.png"));
    QApplication app(argc, argv);

    writePanel({{"clock", "clock-1"}, {"separator", "separator-1"}, {"quicklaunch", "quicklaunch-1"}, {"clock", "clock-2"}});
    PanelHost host;
    host.setupPlug();
    EXPECT(shownApplets(*host.panels().first()) == 4, "every configured applet loads");

    writePanel({{"clock", "clock-2"}, {"systray", "systray-1"}, {"systray", "systray-2"}, {"missing", "missing-1"}});
    host.reload();
    EXPECT(shownApplets(*host.panels().first()) == 2, "reload skips duplicate single applets and missing plugins");

    testReload();
    testNewIcons(home);
    return foresttest::finish("panel_test");
}
