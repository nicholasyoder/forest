// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbarsettings.h"

#include "settingsbinder.h"
#include "taskbarconfig.h"

#include <QCheckBox>
#include <QComboBox>
#include <QSpinBox>

QList<settings_page *> TaskbarSettings::pages()
{
    auto *page = new settings_page(taskbarconfig::path);
    SettingsBinder *binder = SettingsBinder::for_applet("Taskbar", taskbarconfig::path, this);
    connect(page, &settings_page::opened, binder, &SettingsBinder::load);

    auto *layout = new QComboBox;
    layout->addItem(tr("Labelled windows"), false);
    layout->addItem(tr("Grouped icons"), true);
    binder->bind(layout, taskbarconfig::grouped, taskbarconfig::grouped_default, SettingsBinder::item_data(layout));
    page->add_child(new settings_widget(tr("Layout"), tr("A button for each window, or one icon for each app"), layout));

    auto *elsewhere = new QComboBox;
    elsewhere->addItem(tr("Hide"), false);
    elsewhere->addItem(tr("Show on pinned apps"), true);
    binder->bind(elsewhere, taskbarconfig::showelsewhere, taskbarconfig::showelsewhere_default,
                 SettingsBinder::item_data(elsewhere));
    page->add_child(new settings_widget(tr("Windows on other workspaces"),
                                        tr("Clicking a pinned app can switch to its window there"), elsewhere));

    auto *maxWidth = new QSpinBox;
    maxWidth->setRange(40, 1000);
    maxWidth->setSuffix(tr(" px"));
    connect(layout, &QComboBox::currentIndexChanged, maxWidth,
            [layout, maxWidth] { maxWidth->setEnabled(!layout->currentData().toBool()); });
    binder->bind(maxWidth, taskbarconfig::maxbuttonsize, taskbarconfig::maxbuttonsize_default);
    page->add_child(new settings_widget(tr("Maximum button width"), "", maxWidth));

    auto *previews = new QCheckBox;
    binder->bind(previews, taskbarconfig::showpreviews, taskbarconfig::showpreviews_default);
    page->add_child(new settings_widget(tr("Window previews"), tr("Show a live preview when hovering a button"),
                                        previews));

    auto *previewSize = new QSpinBox;
    previewSize->setRange(100, 800);
    previewSize->setSuffix(tr(" px"));
    previewSize->setEnabled(previews->isChecked());
    connect(previews, &QCheckBox::toggled, previewSize, &QWidget::setEnabled);
    binder->bind(previewSize, taskbarconfig::previewsize, taskbarconfig::previewsize_default);
    page->add_child(new settings_widget(tr("Preview size"), tr("Maximum width of the window preview"), previewSize));

    return {page};
}
