// SPDX-License-Identifier: LGPL-3.0-or-later

#include "gpumonitorsettings.h"

#include <QComboBox>
#include <QSettings>
#include <QSignalBlocker>

#include "colorbutton.h"
#include "gpumetrics.h"
#include "gpumonitorconfig.h"
#include "graphmonitorsettings.h"
#include "panelconfig.h"
#include "settingsbinder.h"

using namespace gpumonitorconfig;

namespace {

void populateGpuCombo(QComboBox *combo, const QString &appletId)
{
    QSignalBlocker blocker(combo);
    combo->clear();
    combo->addItem(QObject::tr("Auto (Primary GPU)"), QString());

    const QList<gpumetrics::GpuDevice> gpus = gpumetrics::enumerateDevices();
    bool foundSaved = false;
    const QString saved = QSettings(QStringLiteral("Forest"), panelconfig::instanceSettings(appletId))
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

settings_page *GpuMonitorSettings::create_page(const panel_page_context &context)
{
    settings_page *page = new settings_page(context.path);

    SettingsBinder *binder = SettingsBinder::for_applet(context.applet_id, page);

    settings_widget_group *device_group = new settings_widget_group("Device");
    QComboBox *gpu_combo = new QComboBox;
    populateGpuCombo(gpu_combo, context.applet_id);
    binder->bind(gpu_combo, device, QString(), SettingsBinder::item_data(gpu_combo));
    device_group->add_child(new settings_widget("GPU", "", gpu_combo));

    connect(page, &settings_page::opened, binder, [gpu_combo, binder, id = context.applet_id] {
        populateGpuCombo(gpu_combo, id);
        binder->load();
    });

    settings_widget_group *colors = new settings_widget_group("Colors");
    ColorButton *graph_color = new ColorButton;
    binder->bind_color(graph_color, foregroundcolor, foregroundcolor_default);
    colors->add_child(new settings_widget("Graph", "", graph_color));
    graphmonitorsettings::add_background_color_row(colors, binder);

    page->add_child(device_group);
    page->add_child(colors);
    page->add_child(graphmonitorsettings::make_behavior_group(binder));
    return page;
}
