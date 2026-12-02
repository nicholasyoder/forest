// SPDX-License-Identifier: LGPL-3.0-or-later

#include "memorymonitorsettings.h"

#include <QComboBox>
#include <QTimer>

#include "colorbutton.h"
#include "graphmonitorsettings.h"
#include "memorymonitorconfig.h"
#include "settingsbinder.h"

using namespace memorymonitorconfig;

QList<settings_page*> MemoryMonitorSettings::pages()
{
    settings_page *page = new settings_page(path, "Memory Monitor", "utilities-system-monitor");
    page->set_keywords({"ram", "swap", "usage", "graph", "color"});

    SettingsBinder *binder = SettingsBinder::for_applet(settings_app, path, this);
    connect(page, &settings_page::opened, binder, &SettingsBinder::load);

    settings_widget_group *swap = new settings_widget_group("Swap");
    QComboBox *swap_combo = new QComboBox;
    swap_combo->addItem("Ignore", swap_disabled);
    swap_combo->addItem("Combine with RAM", swap_combine);
    swap_combo->addItem("Show separately", swap_separate);
    binder->bind(swap_combo, swapbehavior, swap_combine, SettingsBinder::item_data(swap_combo));
    swap->add_child(new settings_widget("Swap usage", "", swap_combo));

    settings_widget_group *colors = new settings_widget_group("Colors");
    ColorButton *ram_color = new ColorButton;
    binder->bind_color(ram_color, ramcolor, ramcolor_default, ramopacity);
    colors->add_child(new settings_widget("RAM", "", ram_color));
    ColorButton *swap_color = new ColorButton;
    binder->bind_color(swap_color, swapcolor, swapcolor_default, swapopacity);
    colors->add_child(new settings_widget("Swap", "", swap_color));
    graphmonitorsettings::add_background_color_row(colors, binder);

    // Only a separate swap graph uses its own color.
    // Deferred: on first open, opened (and the load) runs before the rows exist, and showing
    // a parentless control opens it as a window.
    auto sync_swap_color = [swap_combo, swap_color]{
        QTimer::singleShot(0, swap_color, [swap_combo, swap_color]{
            swap_color->setVisible(swap_combo->currentData().toString() == swap_separate);
        });
    };
    connect(swap_combo, &QComboBox::currentIndexChanged, swap_color, sync_swap_color);
    connect(page, &settings_page::opened, swap_color, sync_swap_color);

    page->add_child(swap);
    page->add_child(colors);
    page->add_child(graphmonitorsettings::make_behavior_group(binder));
    return {page};
}
