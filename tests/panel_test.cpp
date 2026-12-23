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
#include <QWindow>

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

void testLayout(const QTemporaryDir &home)
{
    QSettings settings("Forest", "Panel");
    PanelHost host;
    const auto apply = [&](const QList<panelconfig::PluginEntry> &applets, const char *length, const char *alignment) {
        writePanel(applets);
        settings.setValue("panel-1/length", length);
        settings.setValue("panel-1/alignment", alignment);
        settings.sync();
        host.reload();
        for (int i = 0; i < 5; ++i)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    };
    const auto frame = [&] { return host.panels().first()->findChild<QFrame *>("panel"); };
    const auto item = [&](int i) { return widgets(host.panels().first()).at(i)->geometry(); };
    const auto near = [](int a, int b) { return qAbs(a - b) <= 1; };
    const auto mask = [&] { return host.panels().first()->window()->windowHandle()->mask().boundingRect(); };

    const QList<panelconfig::PluginEntry> clock{{"clock", "clock-1"}};
    qApp->setStyleSheet("#panel { min-height: 30; max-height: 30; } #panelButton { min-width: 20px; }"); // thickness comes from the theme
    writePanel(clock);
    host.setupPlug();
    host.panels().first()->window()->move(100, 100); // away from the pointer, which rests at 0,0
    host.panels().first()->window()->resize(800, host.panels().first()->window()->height());
    apply(clock, "full", "start");
    const int width = item(0).width();
    EXPECT(frame()->width() == 800 && item(0).left() == 0 && width < 400 && mask().isEmpty(), "full, start");
    apply(clock, "full", "center");
    EXPECT(near(item(0).center().x(), 400) && item(0).width() == width, "full, center");
    apply(clock, "full", "end");
    EXPECT(item(0).right() == 799 && item(0).width() == width, "full, end");

    const QList<panelconfig::PluginEntry> stretched{
        {"stretcher", "stretcher-1"}, {"clock", "clock-1"}, {"stretcher", "stretcher-2"}};
    apply(stretched, "full", "end");
    EXPECT(near(item(0).width(), item(2).width()) && item(2).right() == 799 && item(1).width() == width, "stretchers share");

    apply(stretched, "contents", "start");
    EXPECT(frame()->geometry().left() == 0 && frame()->width() == width && item(0).width() == 0, "fits, start");
    EXPECT(mask() == QRect(0, 0, width, 30), "rest is click-through");
    apply(stretched, "contents", "end");
    EXPECT(frame()->geometry().right() == 799 && mask().left() == 800 - width && mask().right() == 799, "fits, end");
    apply(stretched, "contents", "center");
    EXPECT(near(frame()->geometry().center().x(), 400) && near(mask().center().x(), 400) && mask().width() == width, "fits, center");
    const QList<panelconfig::PluginEntry> clocks{{"clock", "clock-1"}, {"clock", "clock-2"}};
    apply(clocks, "contents", "center");
    EXPECT(frame()->width() == 2 * width && mask().width() == 2 * width, "grows with its contents");

    // Hidden, the hover strip takes the whole edge.
    settings.setValue("panel-1/autohide", true);
    settings.setValue("panel-1/autohide_delay", 0);
    apply(clocks, "contents", "end");
    QElapsedTimer timer;
    timer.start();
    while (frame()->isVisible() && timer.elapsed() < 3000)
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
    EXPECT(!frame()->isVisible() && mask() == QRect(0, 29, 800, 1), "hover strip");
    host.panels().first()->window()->resize(600, host.panels().first()->window()->height());
    QCoreApplication::processEvents();
    EXPECT(mask() == QRect(0, 29, 600, 1), "strip follows a screen change");
    settings.setValue("panel-1/autohide", false);

    // Only the taskbar gives way when there isn't enough room.
    {
        QSettings taskbar("Forest", "Taskbar");
        taskbar.beginWriteArray("pins");
        for (int i = 0; i < 60; ++i) {
            taskbar.setArrayIndex(i);
            taskbar.setValue("app", addLauncher(home.path(), QString("zzpin%1").arg(i)));
        }
        taskbar.endArray();
    }
    for (const char *length : {"full", "contents"}) {
        apply({{"clock", "clock-1"}, {"taskbar", "taskbar-1"}, {"clock", "clock-2"}}, length, "start");
        EXPECT(host.panels().first()->window()->width() == 600 && frame()->width() == 600, "not wider than the screen");
        EXPECT(item(0).width() == width && item(2).width() == width && item(1).width() == 600 - 2 * width && item(2).right() == 599,
               "taskbar shrunk");
    }
    settings.clear();
    qApp->setStyleSheet({});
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
    testLayout(home);
    testNewIcons(home);
    return foresttest::finish("panel_test");
}
