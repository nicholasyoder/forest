// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"

#include "panel.h"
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

namespace {

void writePanel(const QList<panelconfig::PluginEntry> &applets)
{
    QSettings settings("Forest", "Panel");
    settings.setValue("panels", "panel-1");
    panelconfig::writeApplets(settings, "panel-1", applets);
}

int shownApplets(const panel &host)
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

bool showsIcon(const panel &host, const QString &name)
{
    // Not findChildren<panelbutton *>(): each module has its own copy of the class.
    for (QFrame *button : host.findChildren<QFrame *>("panelButton")) {
        const QIcon icon = static_cast<panelbutton *>(button)->icon();
        if (icon.name() == name && !icon.availableSizes().isEmpty())
            return true;
    }
    return false;
}

bool waitForIcon(const panel &host, const QString &name)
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

    panel host;
    host.setupPlug();
    EXPECT(!showsIcon(host, "zzthemed"), "icon missing at first");
    addIcon(icons + "/hicolor/48x48/apps/zzthemed.png");
    EXPECT(waitForIcon(host, "zzthemed"), "icon added to hicolor shows up");
    addIcon(icons + "/hicolor/64x64/apps/zznewdir.png");
    EXPECT(waitForIcon(host, "zznewdir"), "icon added in a new directory shows up");
    addIcon(icons + "/zztoplevel.png");
    EXPECT(waitForIcon(host, ""), "icon added outside a theme shows up"); // these have no name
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
    panel host;
    host.setupPlug();
    EXPECT(shownApplets(host) == 4, "every configured applet loads");

    writePanel({{"clock", "clock-2"}, {"systray", "systray-1"}, {"systray", "systray-2"}, {"missing", "missing-1"}});
    host.reloadplugins();
    EXPECT(shownApplets(host) == 2, "reload skips duplicate single applets and missing plugins");

    testNewIcons(home);
    return foresttest::finish("panel_test");
}
