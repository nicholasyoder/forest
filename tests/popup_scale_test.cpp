// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"

#include "batterypopup.h"
#include "clipboardpopup.h"
#include "cpupopup.h"
#include "devicespopup.h"
#include "gpupopup.h"
#include "graphwidget.h"
#include "memorypopup.h"
#include "menulist.h"
#include "menumodel.h"
#include "popupscale.h"
#include "popupwidgets.h"
#include "sensorspopup.h"
#include "volumepopup.h"
#include "vrampopup.h"

#include <forest-theme/foresttheme.h>
#include <forestoutlinestyle.h>

#include <QApplication>
#include <QFont>
#include <QFrame>
#include <QGridLayout>
#include <QLayout>
#include <QListView>
#include <QMenu>
#include <QProgressBar>
#include <QRadioButton>
#include <QScrollArea>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <cstdio>

namespace {

void applyTheme(const QString &theme, qreal uiScale = 1.0, qreal textScale = 0.0)
{
    qApp->setProperty("_forest_ui_scale", uiScale);
    const QString dir = QStringLiteral(TEST_THEMES_DIR);
    const QStringList layers = foresttheme::chain(dir, theme);
    const QString css = foresttheme::stylesheet(
        dir, layers, {QStringLiteral("forest"), QStringLiteral("shared")}, uiScale, textScale, 10.0);
    qApp->setStyleSheet(css);
    QApplication::processEvents();
}

void polishTree(QWidget *root)
{
    root->ensurePolished();
    const QList<QWidget *> children = root->findChildren<QWidget *>();
    for (QWidget *w : children)
        w->ensurePolished();
}

void testScaleHelpers()
{
    applyTheme(QStringLiteral("Round-Dark"), 1.0);
    EXPECT(qFuzzyCompare(popupscale::scale(), 1.0), "default ui scale is 1.0");
    EXPECT(popupscale::px(0) == 0 && popupscale::px(8) == 8 && popupscale::px(14) == 14,
           "px() identity at 1.0");

    QWidget host;
    popupscale::watch(&host);
    auto *grid = new QGridLayout(&host);
    popupscale::setMargins(grid, 6, 2, 6, 4);
    popupscale::setGridSpacing(grid, 8, 4);
    EXPECT(grid->contentsMargins() == QMargins(6, 2, 6, 4), "initial margins at 1.0");
    EXPECT(grid->horizontalSpacing() == 8 && grid->verticalSpacing() == 4, "initial grid spacing at 1.0");

    host.ensurePolished();
    applyTheme(QStringLiteral("Round-Dark"), 1.5);
    EXPECT(popupscale::px(8) == 12 && popupscale::px(3) == 5, "px() scales at 1.5");
    EXPECT(grid->contentsMargins() == QMargins(9, 3, 9, 6), "live margins scale to 1.5");
    EXPECT(grid->horizontalSpacing() == 12 && grid->verticalSpacing() == 6, "live grid spacing scales to 1.5");

    // Unpolished widget rescales on first polish.
    applyTheme(QStringLiteral("Round-Dark"), 1.0);
    QWidget lazyHost;
    popupscale::watch(&lazyHost);
    auto *lazyLayout = new QVBoxLayout(&lazyHost);
    popupscale::setSpacing(lazyLayout, 8);
    EXPECT(lazyLayout->spacing() == 8, "initial spacing at 1.0");
    applyTheme(QStringLiteral("Round-Dark"), 1.5);
    lazyHost.ensurePolished();
    EXPECT(lazyLayout->spacing() == 12, "unpolished widget rescales on polish");

    applyTheme(QStringLiteral("Round-Dark"), 1.0);
}

void testBatteryPopup()
{
    applyTheme(QStringLiteral("Round-Dark"), 1.0);
    BatteryPopup popup;

    QList<BatteryInfo> sys;
    for (int i = 0; i < 10; ++i) {
        BatteryInfo b;
        b.type = BatteryInfo::TypeBattery;
        b.isPresent = true;
        b.percentage = 65.0;
        b.state = BatteryInfo::StateDischarging;
        b.model = QStringLiteral("Very Long Battery Model Name That Must Elide Cleanly %1").arg(i);
        sys.append(b);
    }
    popup.setDevices(sys, {}, 20, 10);
    polishTree(&popup);
    popup.adjustSize();

    auto *icon = popup.findChild<PopupIcon *>(QStringLiteral("batteryIcon"));
    auto *bar = popup.findChild<QProgressBar *>(QStringLiteral("batteryBar"));
    auto *row = popup.findChild<QFrame *>(QStringLiteral("batteryRow"));
    auto *scroll = popup.findChild<QScrollArea *>(QStringLiteral("batteryScroll"));
    EXPECT(icon && bar && row && scroll, "battery popup children exist");
    EXPECT(popup.minimumWidth() == 280, "batteryPopup min-width 280 at 100%");
    EXPECT(icon->iconSize() == QSize(24, 24), "batteryIcon 24x24 at 100%");
    EXPECT(bar->minimumHeight() == 4 && bar->maximumHeight() == 4, "batteryBar height 4 at 100%");
    EXPECT(row->contentsMargins() == QMargins(9, 7, 9, 7), "batteryRow QSS border+padding at 100%");
    EXPECT(scroll->maximumHeight() == 360, "batteryScroll max-height 360 at 100%");
    EXPECT(scroll->height() <= 360 && scroll->sizeHint().height() > 360, "batteryScroll caps tall list at 100%");

    applyTheme(QStringLiteral("Round-Dark"), 1.5);
    polishTree(&popup);
    popup.adjustSize();
    EXPECT(popup.minimumWidth() == 420, "batteryPopup min-width 420 at 150%");
    EXPECT(icon->iconSize() == QSize(36, 36), "batteryIcon 36x36 at 150%");
    EXPECT(bar->minimumHeight() == 6 && bar->maximumHeight() == 6, "batteryBar height 6 at 150%");
    EXPECT(row->contentsMargins() == QMargins(13, 10, 13, 10), "batteryRow QSS border+padding at 150%");
    EXPECT(scroll->maximumHeight() == 540, "batteryScroll max-height 540 at 150%");
}

void testDevicesPopup()
{
    applyTheme(QStringLiteral("Round-Dark"), 1.0);
    DevicesPopup popup;

    QList<mounts::MountItem> items;
    for (int i = 0; i < 8; ++i) {
        mounts::MountItem it;
        it.id = QStringLiteral("dev-%1").arg(i);
        it.kind = QStringLiteral("removable");
        it.name = QStringLiteral("External Storage Volume With Very Long Display Name %1").arg(i);
        it.subtitle = QStringLiteral("/run/media/user/long-mount-point-path-%1").arg(i);
        it.mounted = true;
        it.canUnmount = true;
        it.canEject = true;
        it.totalBytes = 1000;
        it.freeBytes = 400;
        items.append(it);
    }
    popup.setItems(items);
    polishTree(&popup);
    popup.adjustSize();

    auto *icon = popup.findChild<PopupIcon *>(QStringLiteral("deviceIcon"));
    auto *btn = popup.findChild<QToolButton *>(QStringLiteral("deviceActionButton"));
    auto *bar = popup.findChild<QProgressBar *>(QStringLiteral("deviceUsageBar"));
    auto *scroll = popup.findChild<QScrollArea *>(QStringLiteral("devicesScroll"));
    EXPECT(icon && btn && bar && scroll, "devices popup children exist");
    EXPECT(popup.minimumWidth() == 300, "devicesPopup min-width 300 at 100%");
    EXPECT(popup.width() == 300, "devicesPopup does not grow beyond 300 for long elided names");
    EXPECT(icon->iconSize() == QSize(24, 24), "deviceIcon 24x24 at 100%");
    EXPECT(btn->iconSize() == QSize(16, 16), "deviceActionButton iconSize 16x16 at 100%");
    EXPECT(bar->minimumHeight() == 4 && bar->maximumHeight() == 4, "deviceUsageBar height 4 at 100%");
    EXPECT(scroll->maximumHeight() == 380, "devicesScroll max-height 380 at 100%");

    applyTheme(QStringLiteral("Round-Dark"), 1.5);
    polishTree(&popup);
    popup.adjustSize();
    EXPECT(popup.minimumWidth() == 450, "devicesPopup min-width 450 at 150%");
    EXPECT(icon->iconSize() == QSize(36, 36), "deviceIcon 36x36 at 150%");
    EXPECT(btn->iconSize() == QSize(24, 24), "deviceActionButton iconSize 24x24 at 150%");
    EXPECT(scroll->maximumHeight() == 570, "devicesScroll max-height 570 at 150%");
}

void testVolumePopup()
{
    applyTheme(QStringLiteral("Round-Dark"), 1.0);
    VolumePopup popup;

    volume::VolumeState state;
    state.connected = true;
    state.maxVolume = 150;
    state.step = 5;
    for (int i = 0; i < 2; ++i) {
        volume::VolumeDevice d;
        d.name = QStringLiteral("sink-%1").arg(i);
        d.description = QStringLiteral("Analog Stereo Output Device With A Long Name %1").arg(i);
        d.volume = 75;
        d.isDefault = (i == 0);
        state.sinks.append(d);
    }
    popup.setState(state, {}, {}, false);
    polishTree(&popup);
    popup.adjustSize();

    auto *muteBtn = popup.findChild<QToolButton *>(QStringLiteral("volumeMuteButton"));
    auto *radio = popup.findChild<QRadioButton *>(QStringLiteral("volumeDefaultRadio"));
    auto *row = popup.findChild<QFrame *>(QStringLiteral("volumeRow"));
    auto *percent = popup.findChild<QLabel *>(QStringLiteral("volumePercent"));
    auto *scroll = popup.findChild<QScrollArea *>(QStringLiteral("volumeScroll"));
    EXPECT(muteBtn && radio && row && percent && scroll, "volume popup children exist");
    EXPECT(popup.width() == 300, "volumePopup width 300 at 100%");
    EXPECT(row->contentsMargins() == QMargins(2, 6, 8, 6), "volumeRow padding balances mute button hover area at 100%");
    EXPECT(muteBtn->iconSize() == QSize(16, 16), "volumeMuteButton iconSize 16x16 at 100%");
    const QSize baseMuteSize = muteBtn->sizeHint();
    EXPECT(baseMuteSize.width() >= 26 && baseMuteSize.height() >= 26,
           "volumeMuteButton sizes from QSS iconSize+padding at 100%");
    EXPECT(radio->sizeHint() == QSize(14, 14),
           "volumeDefaultRadio sizeHint 14x14 from QSS at 100%");
    EXPECT(scroll->maximumHeight() == 420, "volumeScroll max-height 420 at 100%");
    const int basePercentMinW = percent->minimumWidth();
    EXPECT(basePercentMinW >= 36, "volumePercent reserves width for Muted/150%");

    // Larger text size without changing UI scale must widen the percent label so "Muted" fits.
    applyTheme(QStringLiteral("Round-Dark"), 1.0, 1.5);
    polishTree(&popup);
    EXPECT(percent->minimumWidth() > basePercentMinW, "volumePercent widens with text scale");

    applyTheme(QStringLiteral("Round-Dark"), 1.5);
    polishTree(&popup);
    popup.adjustSize();
    EXPECT(popup.width() == 450, "volumePopup width 450 at 150%");
    EXPECT(muteBtn->iconSize() == QSize(24, 24), "volumeMuteButton iconSize 24x24 at 150%");
    EXPECT(scroll->maximumHeight() == 630, "volumeScroll max-height 630 at 150%");
}

void testClipboardPopup()
{
    applyTheme(QStringLiteral("Round-Dark"), 1.0);
    ClipboardPopup popup;

    QList<clipboard::ClipboardItem> items;
    for (int i = 0; i < 3; ++i) {
        clipboard::ClipboardItem it;
        it.id = QStringLiteral("id-%1").arg(i);
        it.kind = QStringLiteral("text");
        it.preview = QStringLiteral("Clipboard entry %1").arg(i);
        it.charCount = 18;
        it.lineCount = 1;
        it.active = (i == 0);
        it.pinned = (i == 0);
        items.append(it);
    }
    popup.setItems(items, true);
    polishTree(&popup);
    popup.adjustSize();

    auto *headerBtn = popup.findChild<QToolButton *>(QStringLiteral("clipboardHeaderButton"));
    auto *list = popup.findChild<QListView *>(QStringLiteral("clipboardList"));
    EXPECT(headerBtn && list, "clipboard popup children exist");
    EXPECT(popup.width() == 340, "clipboardPopup width 340 at 100%");
    EXPECT(headerBtn->iconSize() == QSize(16, 16), "clipboardHeaderButton iconSize 16x16 at 100%");
    EXPECT(list->maximumHeight() == 420, "clipboardList max-height 420 at 100%");
    const int baseListH = list->sizeHint().height();
    EXPECT(baseListH > 0 && baseListH < 420, "clipboardList sizes to 3 items at 100%");

    applyTheme(QStringLiteral("Round-Dark"), 1.5);
    polishTree(&popup);
    popup.adjustSize();
    EXPECT(popup.width() == 510, "clipboardPopup width 510 at 150%");
    EXPECT(headerBtn->iconSize() == QSize(24, 24), "clipboardHeaderButton iconSize 24x24 at 150%");
    EXPECT(list->maximumHeight() == 630, "clipboardList max-height 630 at 150%");
    EXPECT(list->sizeHint().height() > baseListH + 30, "clipboardList rows grow at 150%");
}

void testMonitorPopups()
{
    applyTheme(QStringLiteral("Round-Dark"), 1.0);

    CpuPopup cpu;
    cpu.ensureCores({0, 1, 2, 3});
    polishTree(&cpu);
    cpu.adjustSize();
    auto *cpuScroll = cpu.findChild<QScrollArea *>(QStringLiteral("cpuCoresScroll"));
    const QList<graphwidget *> cpuGraphs = cpu.findChildren<graphwidget *>(QStringLiteral("monitorGraph"));
    EXPECT(cpu.width() == 340, "CpuPopup 2-col width 340 at 100%");
    EXPECT(cpuScroll && cpuScroll->maximumHeight() == 340, "cpuCoresScroll max-height 340 at 100%");
    EXPECT(cpuGraphs.size() == 5, "CpuPopup has 1 total + 4 core graphs");
    EXPECT(cpuGraphs.first()->minimumHeight() == 52 && cpuGraphs.first()->maximumHeight() == 52,
           "CpuPopup total graph height 52 at 100%");
    EXPECT(cpuGraphs.last()->minimumHeight() == 34 && cpuGraphs.last()->maximumHeight() == 34,
           "CpuPopup core graph height 34 at 100%");

    QList<int> tenCores;
    for (int i = 0; i < 10; ++i)
        tenCores.append(i);
    cpu.ensureCores(tenCores);
    polishTree(&cpu);
    cpu.adjustSize();
    EXPECT(cpu.width() == 390, "CpuPopup 3-col width 390 at 100%");

    QList<int> sixteenCores;
    for (int i = 0; i < 16; ++i)
        sixteenCores.append(i);
    cpu.ensureCores(sixteenCores);
    polishTree(&cpu);
    cpu.adjustSize();
    EXPECT(cpu.width() == 440, "CpuPopup 4-col width 440 at 100%");

    MemoryPopup mem;
    polishTree(&mem);
    mem.adjustSize();
    auto *memGraph = mem.findChild<graphwidget *>(QStringLiteral("monitorGraph"));
    EXPECT(mem.width() == 340 && memGraph && memGraph->minimumHeight() == 52, "MemoryPopup 100% sizes");

    GpuPopup gpu;
    polishTree(&gpu);
    gpu.adjustSize();
    auto *gpuGraph = gpu.findChild<graphwidget *>(QStringLiteral("monitorGraph"));
    EXPECT(gpu.width() == 340 && gpuGraph && gpuGraph->minimumHeight() == 52, "GpuPopup 100% sizes");

    VramPopup vram;
    polishTree(&vram);
    vram.adjustSize();
    auto *vramGraph = vram.findChild<graphwidget *>(QStringLiteral("monitorGraph"));
    EXPECT(vram.width() == 340 && vramGraph && vramGraph->minimumHeight() == 52, "VramPopup 100% sizes");

    SensorsPopup sensors;
    sensors.setSensors({{QStringLiteral("s1"), QStringLiteral("chip"), QStringLiteral("Package id 0")}});
    polishTree(&sensors);
    sensors.adjustSize();
    auto *sensorGraph = sensors.findChild<graphwidget *>(QStringLiteral("monitorGraph"));
    auto *sensorScroll = sensors.findChild<QScrollArea *>(QStringLiteral("sensorsScroll"));
    EXPECT(sensors.width() == 340, "SensorsPopup width 340 at 100%");
    EXPECT(sensorGraph && sensorGraph->minimumHeight() == 36 && sensorGraph->maximumHeight() == 36,
           "SensorsPopup graph height 36 at 100%");
    EXPECT(sensorScroll && sensorScroll->maximumHeight() == 400, "sensorsScroll max-height 400 at 100%");

    applyTheme(QStringLiteral("Round-Dark"), 1.5);
    polishTree(&cpu);
    polishTree(&mem);
    polishTree(&gpu);
    polishTree(&vram);
    polishTree(&sensors);
    cpu.adjustSize();
    mem.adjustSize();
    gpu.adjustSize();
    vram.adjustSize();
    sensors.adjustSize();
    EXPECT(cpu.width() == 660, "CpuPopup 4-col width 660 at 150%");
    EXPECT(cpuScroll->maximumHeight() == 510, "cpuCoresScroll max-height 510 at 150%");
    EXPECT(mem.width() == 510 && memGraph->minimumHeight() == 78, "MemoryPopup 150% sizes");
    EXPECT(gpu.width() == 510 && gpuGraph->minimumHeight() == 78, "GpuPopup 150% sizes");
    EXPECT(vram.width() == 510 && vramGraph->minimumHeight() == 78, "VramPopup 150% sizes");
    EXPECT(sensors.width() == 510 && sensorGraph->minimumHeight() == 54 && sensorScroll->maximumHeight() == 600,
           "SensorsPopup 150% sizes");
}

void testCircleMenuTextGrowth()
{
    applyTheme(QStringLiteral("Circle-Dark"), 1.0, 1.0);
    MenuList list(QStringLiteral("mainMenuList"));
    list.menuModel()->setEntries({{MenuEntry::Category, QStringLiteral("a"), QStringLiteral("Applications"), {}, {}, {}, {}}});
    list.ensurePolished();
    const int baseListRowH = list.sizeHintForRow(0);
    EXPECT(baseListRowH == 32, "Circle-Dark mainMenuList row height is 32 at 100%");

    QMenu menu;
    QAction *act = menu.addAction(QStringLiteral("Settings"));
    menu.ensurePolished();
    const int baseMenuRowH = menu.actionGeometry(act).height();
    EXPECT(baseMenuRowH == 32, "Circle-Dark QMenu item height is 32 at 100%");

    // 100% UI size + 200% text size: items must expand vertically instead of clipping at 18px.
    applyTheme(QStringLiteral("Circle-Dark"), 1.0, 2.0);
    list.ensurePolished();
    menu.ensurePolished();
    const int tallListRowH = list.sizeHintForRow(0);
    const int tallMenuRowH = menu.actionGeometry(act).height();
    EXPECT(tallListRowH > baseListRowH, "Circle-Dark mainMenuList row grows for 200% text");
    EXPECT(tallMenuRowH > baseMenuRowH, "Circle-Dark QMenu item grows for 200% text");
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setStyle(new ForestOutlineStyle);
    QFont f(foresttheme::defaultSystemFontFamily());
    f.setPointSizeF(foresttheme::defaultSystemFontSize());
    app.setFont(f);

    testScaleHelpers();
    testBatteryPopup();
    testDevicesPopup();
    testVolumePopup();
    testClipboardPopup();
    testMonitorPopups();
    testCircleMenuTextGrowth();

    return foresttest::finish("popup_scale_test");
}
