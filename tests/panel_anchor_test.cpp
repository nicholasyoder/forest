// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "panel/panel-library/panelanchor.h"
#include "panel/panel-library/panelconfig.h"
#include "panel/panel-library/panelpluginterface.h"
#include "library/pluginutills/app_plugin_interface.h"
#include "library/pluginutills/pluginloader.h"
#include "library/pluginutills/settings_plugin_interface.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QTemporaryDir>
#include <QWidget>

namespace {

void testPanelAnchorEdges()
{
    QWidget panelTopLevel;
    panelTopLevel.setGeometry(0, 0, 1000, 32);

    QWidget launcher(&panelTopLevel);
    launcher.setGeometry(100, 2, 40, 28);

    // Default edge when unset is BottomEdge.
    EXPECT(panelEdge(&launcher) == Qt::BottomEdge, "default panel edge is BottomEdge");

    // Bottom edge -> popup opens above (TopEdge anchor & gravity).
    setPanelEdge(&panelTopLevel, Qt::BottomEdge);
    {
        const PanelAnchor a = panelAnchor(&launcher, CenteredOnWidget);
        EXPECT(a.rect == QRect(100, 0, 40, 32), "bottom CenteredOnWidget rect spans panel height");
        EXPECT(a.anchor == Qt::Edges(Qt::TopEdge), "bottom CenteredOnWidget anchor is TopEdge");
        EXPECT(a.gravity == Qt::Edges(Qt::TopEdge), "bottom CenteredOnWidget gravity is TopEdge");

        const PanelAnchor e = panelAnchor(&launcher, EdgeAlignedOnWidget);
        EXPECT(e.anchor == (Qt::TopEdge | Qt::LeftEdge), "bottom EdgeAlignedOnWidget anchor");
        EXPECT(e.gravity == (Qt::TopEdge | Qt::RightEdge), "bottom EdgeAlignedOnWidget gravity");
    }

    // Top edge -> popup opens below (BottomEdge anchor & gravity).
    setPanelEdge(&panelTopLevel, Qt::TopEdge);
    {
        const PanelAnchor a = panelAnchor(&launcher, CenteredOnWidget);
        EXPECT(a.rect == QRect(100, 0, 40, 32), "top CenteredOnWidget rect");
        EXPECT(a.anchor == Qt::Edges(Qt::BottomEdge), "top CenteredOnWidget anchor is BottomEdge");
        EXPECT(a.gravity == Qt::Edges(Qt::BottomEdge), "top CenteredOnWidget gravity is BottomEdge");
    }

    // Vertical panels (LeftEdge / RightEdge).
    panelTopLevel.setGeometry(0, 0, 56, 800);
    launcher.setGeometry(4, 120, 48, 36);

    setPanelEdge(&panelTopLevel, Qt::LeftEdge);
    {
        const PanelAnchor a = panelAnchor(&launcher, CenteredOnWidget);
        EXPECT(a.rect == QRect(0, 120, 56, 36), "left CenteredOnWidget rect spans panel width");
        EXPECT(a.anchor == Qt::Edges(Qt::RightEdge), "left CenteredOnWidget anchor is RightEdge");
        EXPECT(a.gravity == Qt::Edges(Qt::RightEdge), "left CenteredOnWidget gravity is RightEdge");

        const PanelAnchor e = panelAnchor(&launcher, EdgeAlignedOnWidget);
        EXPECT(e.anchor == (Qt::RightEdge | Qt::TopEdge), "left EdgeAlignedOnWidget anchor");
        EXPECT(e.gravity == (Qt::RightEdge | Qt::BottomEdge), "left EdgeAlignedOnWidget gravity");
    }

    setPanelEdge(&panelTopLevel, Qt::RightEdge);
    {
        const PanelAnchor a = panelAnchor(&launcher, CenteredOnWidget);
        EXPECT(a.rect == QRect(0, 120, 56, 36), "right CenteredOnWidget rect spans panel width");
        EXPECT(a.anchor == Qt::Edges(Qt::LeftEdge), "right CenteredOnWidget anchor is LeftEdge");
        EXPECT(a.gravity == Qt::Edges(Qt::LeftEdge), "right CenteredOnWidget gravity is LeftEdge");
    }
}

void testPanelConfigHelpers()
{
    EXPECT(panelconfig::appletNameFromLegacyPath(QStringLiteral("/usr/lib64/forest/panel/libclock.so")) == "clock",
           "extract name from /usr/lib64 path");
    EXPECT(panelconfig::appletNameFromLegacyPath(QStringLiteral("/usr/lib/forest/panel/libmainmenu.so")) == "mainmenu",
           "extract name from /usr/lib path");
    EXPECT(panelconfig::appletNameFromLegacyPath(QStringLiteral("separator")) == "separator",
           "preserve separator");
    EXPECT(panelconfig::appletNameFromLegacyPath(QStringLiteral("seperator")) == "separator",
           "normalize legacy seperator spelling");
    EXPECT(panelconfig::appletNameFromLegacyPath(QStringLiteral("clock")) == "clock",
           "preserve bare applet name");
    EXPECT(panelconfig::appletNameFromLibraryFile(QStringLiteral("libwindowlist.so")) == "windowlist",
           "appletNameFromLibraryFile valid");
    EXPECT(panelconfig::appletNameFromLibraryFile(QStringLiteral("windowlist.so")).isEmpty(),
           "appletNameFromLibraryFile rejects non-lib prefix");
    EXPECT(panelconfig::appletLibraryPath(QStringLiteral("clock"), QStringLiteral("/opt/p")) == "/opt/p/libclock.so",
           "appletLibraryPath builds expected .so path");
    EXPECT(panelconfig::appletLibraryPath(QStringLiteral("separator")).isEmpty(),
           "separator has no library path");
    EXPECT(panelconfig::appletLibraryPath(QStringLiteral("../escape")).isEmpty(),
           "reject path traversal in applet name");
    EXPECT(panelconfig::edgeFromPosition(QStringLiteral("Top")) == Qt::TopEdge, "Top -> TopEdge");
    EXPECT(panelconfig::edgeFromPosition(QStringLiteral("left")) == Qt::LeftEdge, "left -> LeftEdge");
    EXPECT(panelconfig::edgeFromPosition(QStringLiteral("RIGHT")) == Qt::RightEdge, "RIGHT -> RightEdge");
    EXPECT(panelconfig::edgeFromPosition(QStringLiteral("unknown")) == Qt::BottomEdge, "default -> BottomEdge");
}

void testPluginLoaderRejectsNonPlugin()
{
    QTemporaryDir dir;
    EXPECT(dir.isValid(), "temp dir valid");
    const QString bogus = dir.filePath(QStringLiteral("libfake.so"));
    QFile f(bogus);
    EXPECT(f.open(QIODevice::WriteOnly), "create bogus file");
    f.write("not an elf plugin");
    f.close();

    QString err;
    const auto meta = pluginloader::readMetadata(bogus, QLatin1String("forest.panel.applet.factory/4"), &err);
    EXPECT(!meta.has_value() && !err.isEmpty(), "readMetadata rejects non-plugin with error");
}

void testMultiInstanceFactoryAndIidChecks()
{
    const QString clockSo = QStringLiteral(TEST_CLOCK_APPLET_PATH);
    const QString panelSettingsSo = QStringLiteral(TEST_PANEL_SETTINGS_PATH);

    QString err;
    const auto clockMeta = pluginloader::readMetadata(
        clockSo, QLatin1String(FOREST_PANEL_APPLET_FACTORY_IID), &err);
    EXPECT(clockMeta.has_value(), "clock applet metadata readable with factory IID");
    EXPECT(clockMeta->value(QStringLiteral("name")).toString() == "Clock", "clock metadata name");
    EXPECT(clockMeta->value(QStringLiteral("settings")).toString() == "desktop/panel/clock",
           "clock metadata settings path");

    // Cross-interface IID mismatch must be rejected without loading.
    err.clear();
    EXPECT(!pluginloader::readMetadata(clockSo, QLatin1String(FOREST_SETTINGS_PLUGIN_IID), &err).has_value()
               && err.contains(QStringLiteral("IID mismatch")),
           "clock applet rejected under settings IID");
    err.clear();
    EXPECT(!pluginloader::readMetadata(panelSettingsSo, QLatin1String(FOREST_PANEL_APPLET_FACTORY_IID), &err).has_value()
               && err.contains(QStringLiteral("IID mismatch")),
           "panel-settings rejected under panel applet IID");
    EXPECT(pluginloader::readMetadata(panelSettingsSo, QLatin1String(FOREST_SETTINGS_PLUGIN_IID)).has_value(),
           "panel-settings accepted under settings IID");

    // Create two independent applet instances from the same factory singleton.
    QJsonObject loadedMeta;
    PanelAppletFactory *factory = pluginloader::load<PanelAppletFactory>(
        clockSo, QLatin1String(FOREST_PANEL_APPLET_FACTORY_IID), &err, &loadedMeta);
    EXPECT(factory != nullptr, "clock factory loaded");

    QWidget host;
    setPanelEdge(&host, Qt::TopEdge);
    PanelAppletContext ctx1{QStringLiteral("clock-1"), Qt::TopEdge, Qt::Horizontal, nullptr};
    PanelAppletContext ctx2{QStringLiteral("clock-2"), Qt::TopEdge, Qt::Horizontal, nullptr};
    PanelApplet *a1 = factory->create(ctx1, &host);
    PanelApplet *a2 = factory->create(ctx2, &host);
    EXPECT(a1 != nullptr && a2 != nullptr && a1 != a2, "factory creates distinct applet instances");
    EXPECT(a1->widget() != nullptr && a2->widget() != nullptr && a1->widget() != a2->widget(),
           "instances own distinct widgets");

    a1->reloadSettings();
    a2->reloadSettings();
    QMenu menu;
    a1->populateContextMenu(&menu, a1->widget());

    delete a1;
    // Second instance must still be alive and functional after destroying the first.
    a2->reloadSettings();
    delete a2;
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    testPanelAnchorEdges();
    testPanelConfigHelpers();
    testPluginLoaderRejectsNonPlugin();
    testMultiInstanceFactoryAndIidChecks();
    return foresttest::finish("panel_anchor_test");
}
