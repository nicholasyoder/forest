// SPDX-License-Identifier: LGPL-3.0-or-later

// Opens every settings page there is, to catch modules that don't load and pages that crash.

#include "test.h"
#include "dbus_fakes.h"

#include "library/fstyleloader/fstyleloader.h"
#include "panelpages.h"
#include "settingsmanager.h"

#include <QApplication>
#include <QTemporaryDir>
#include <QTreeView>

namespace {

void testAllPages()
{
    const QString dir = QStringLiteral(FOREST_LIB_DIR) + "/settings";
    const QHash<QString, panelpages::Module> modules = panelpages::scanModules(dir);
    QList<settings_page_info> pages = settingspages::scan(dir, QLatin1String(FOREST_SETTINGS_PLUGIN_IID));
    EXPECT(!pages.isEmpty() && modules.contains(""), "modules found");

    // One applet of each kind that has a page.
    QList<panelconfig::PluginEntry> applets;
    for (auto it = modules.cbegin(); it != modules.cend(); ++it)
        if (!it.key().isEmpty())
            applets.append({it.key(), it.key() + "-1"});
    {
        QSettings settings("Forest", "Panel");
        settings.setValue("panels", "panel-1");
        panelconfig::writeApplets(settings, "panel-1", applets);
        for (const panelpages::Page &page : panelpages::pages(panelconfig::readPanels(settings), modules))
            pages.append(page.info);
    }
    EXPECT(pages.size() >= applets.size() + 2, "panel pages listed");

    SettingsManager window;
    window.load_settings_ui();
    window.show();
    const QTreeView *tree = window.findChild<QTreeView *>("settingsCategoryTree");

    // Some pages rebuild themselves each time they're opened, which has crashed on the third.
    for (int pass = 1; pass <= 3; ++pass) {
        for (const settings_page_info &page : std::as_const(pages)) {
            std::printf("pass %d: %s\n", pass, qPrintable(page.path));
            std::fflush(stdout);
            window.open_path(page.path);
            foresttest::processFor(10);
            // The only page of a category takes its place. Unknown paths open the first page.
            const QString shown = tree->currentIndex().data().toString();
            EXPECT(shown == page.name || shown == settingspages::categoryTitle(page.path), qPrintable("opened " + page.path));
        }
    }
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:");
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", "disabled:");
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    qputenv("XDG_DATA_HOME", home.filePath("data").toUtf8());
    qputenv("XDG_CACHE_HOME", home.filePath("cache").toUtf8());
    qunsetenv("WAYLAND_DISPLAY");
    QApplication app(argc, argv);
    fstyleloader::apply("settings");
    testAllPages();
    return foresttest::finish("settings_pages_test");
}
