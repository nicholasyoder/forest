// SPDX-License-Identifier: LGPL-3.0-or-later

#include "vrammonitorsettings.h"

#include <QComboBox>
#include <QSettings>
#include <QSignalBlocker>

#include "colorbutton.h"
#include "gpumetrics.h"
#include "graphmonitorsettings.h"
#include "settingsbinder.h"
#include "vrammonitorconfig.h"

using namespace vrammonitorconfig;

namespace {

void populateGpuCombo(QComboBox *combo)
{
    QSignalBlocker blocker(combo);
    combo->clear();
    combo->addItem(QObject::tr("Auto (Primary GPU)"), QString());

    const QList<gpumetrics::GpuDevice> gpus = gpumetrics::enumerateDevices();
    bool foundSaved = false;
    const QString saved = QSettings(QStringLiteral("Forest"), QLatin1String(settings_app))
                              .value(QLatin1String(device))
                              .toString()
                              .trimmed();

    for (const gpumetrics::GpuDevice &gpu : gpus) {
        combo->addItem(gpu.displayLabel(), gpu.id);
        if (gpu.id == saved)
            foundSaved = true;
    }
    if (!saved.isEmpty() && !foundSaved)
        combo->addItem(QObject::tr("%1 (unavailable)").arg(saved), saved);
}

} // namespace

QList<settings_page *> VramMonitorSettings::pages()
{
    settings_page *page = new settings_page(path, "VRAM Monitor", "utilities-system-monitor");
    page->set_keywords({"vram", "gpu", "memory", "graphics", "gtt", "usage", "graph", "color"});

    SettingsBinder *binder = SettingsBinder::for_applet(settings_app, path, this);

    settings_widget_group *device_group = new settings_widget_group("Device");
    QComboBox *gpu_combo = new QComboBox;
    populateGpuCombo(gpu_combo);
    binder->bind(gpu_combo, device, QString(), SettingsBinder::item_data(gpu_combo));
    device_group->add_child(new settings_widget("GPU", "", gpu_combo));

    connect(page, &settings_page::opened, binder, [gpu_combo, binder] {
        populateGpuCombo(gpu_combo);
        binder->load();
    });

    settings_widget_group *colors = new settings_widget_group("Colors");
    ColorButton *vram_color = new ColorButton;
    binder->bind_color(vram_color, vramcolor, vramcolor_default);
    colors->add_child(new settings_widget("VRAM", "", vram_color));
    ColorButton *gtt_color = new ColorButton;
    binder->bind_color(gtt_color, gttcolor, gttcolor_default);
    colors->add_child(new settings_widget("Shared (GTT)", "", gtt_color));
    graphmonitorsettings::add_background_color_row(colors, binder);

    page->add_child(device_group);
    page->add_child(colors);
    page->add_child(graphmonitorsettings::make_behavior_group(binder));
    return {page};
}
