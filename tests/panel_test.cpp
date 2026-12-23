// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"

#include "panel.h"
#include "panelconfig.h"

#include <QApplication>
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

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:");
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    QApplication app(argc, argv);

    writePanel({{"clock", "clock-1"}, {"separator", "separator-1"}, {"quicklaunch", "quicklaunch-1"}, {"clock", "clock-2"}});
    panel host;
    host.setupPlug();
    EXPECT(shownApplets(host) == 4, "every configured applet loads");

    writePanel({{"clock", "clock-2"}, {"systray", "systray-1"}, {"systray", "systray-2"}, {"missing", "missing-1"}});
    host.reloadplugins();
    EXPECT(shownApplets(host) == 2, "reload skips duplicate single applets and missing plugins");
    return foresttest::finish("panel_test");
}
