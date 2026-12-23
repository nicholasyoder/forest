// SPDX-License-Identifier: LGPL-3.0-or-later

#include "cpumonitorsettings.h"

#include "colorbutton.h"
#include "cpumonitorconfig.h"
#include "graphmonitorsettings.h"
#include "settingsbinder.h"

using namespace cpumonitorconfig;

settings_page *CpuMonitorSettings::create_page(const panel_page_context &context)
{
    settings_page *page = new settings_page(context.path);

    SettingsBinder *binder = SettingsBinder::for_applet(context.applet_id, page);
    connect(page, &settings_page::opened, binder, &SettingsBinder::load);

    settings_widget_group *colors = new settings_widget_group("Colors");
    ColorButton *graph_color = new ColorButton;
    binder->bind_color(graph_color, foregroundcolor, foregroundcolor_default, foregroundopacity);
    colors->add_child(new settings_widget("Graph", "", graph_color));
    graphmonitorsettings::add_background_color_row(colors, binder);

    page->add_child(colors);
    page->add_child(graphmonitorsettings::make_behavior_group(binder));
    return page;
}
