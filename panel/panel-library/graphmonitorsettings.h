// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAPHMONITORSETTINGS_H
#define GRAPHMONITORSETTINGS_H

#include <QLineEdit>
#include <QSpinBox>

#include "colorbutton.h"
#include "graphmonitorconfig.h"
#include "settings_plugin_interface.h"
#include "settingsbinder.h"

namespace graphmonitorsettings {

inline ColorButton *add_background_color_row(settings_widget_group *colors, SettingsBinder *binder)
{
    namespace cfg = graphmonitorconfig;
    auto *back_color = new ColorButton;
    binder->bind_color(back_color, cfg::backgroundcolor, cfg::backgroundcolor_default, cfg::backgroundopacity);
    colors->add_child(new settings_widget("Background", "", back_color));
    return back_color;
}

inline settings_widget_group *make_behavior_group(SettingsBinder *binder)
{
    namespace cfg = graphmonitorconfig;
    auto *behavior = new settings_widget_group("Behavior");

    auto *interval = new QSpinBox;
    interval->setRange(100, 10000);
    interval->setSingleStep(100);
    interval->setSuffix(" ms");
    binder->bind(interval, cfg::updateinterval, cfg::updateinterval_default);
    behavior->add_child(new settings_widget("Update interval", "", interval));

    auto *width_box = new QSpinBox;
    width_box->setRange(10, 500);
    width_box->setSuffix(" px");
    binder->bind(width_box, cfg::width, cfg::width_default);
    behavior->add_child(new settings_widget("Length", "Along the panel", width_box));

    auto *command_edit = new QLineEdit;
    command_edit->setPlaceholderText("e.g. lxtask");
    binder->bind(command_edit, cfg::command, QString());
    behavior->add_child(new settings_widget("Monitor command", "Button in the popup to launch an app", command_edit));

    return behavior;
}

} // namespace graphmonitorsettings

#endif // GRAPHMONITORSETTINGS_H
