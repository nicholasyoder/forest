// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbarsettings.h"

#include "settingsbinder.h"
#include "taskbarconfig.h"

#include <QCheckBox>
#include <QComboBox>
#include <QSpinBox>
#include <QStandardItemModel>

settings_page *TaskbarSettings::create_page(const panel_page_context &context)
{
    auto *page = new settings_page(context.path);
    SettingsBinder *binder = SettingsBinder::for_applet(context.applet_id, page, "Taskbar");
    connect(page, &settings_page::opened, binder, &SettingsBinder::load);

    auto *buttons = new settings_widget_group(tr("Buttons"));
    auto *layout = new QComboBox;
    layout->addItem(tr("Labelled windows"), false);
    layout->addItem(tr("Grouped icons"), true);
    binder->bind(layout, taskbarconfig::grouped, taskbarconfig::grouped_default, SettingsBinder::item_data(layout));
    buttons->add_child(new settings_widget(tr("Layout"), tr("A button for each window, or one icon for each app"),
                                           layout));

    auto *maxWidth = new QSpinBox;
    maxWidth->setRange(40, 1000);
    maxWidth->setSuffix(tr(" px"));
    connect(layout, &QComboBox::currentIndexChanged, maxWidth,
            [layout, maxWidth] { maxWidth->setEnabled(!layout->currentData().toBool()); });
    binder->bind(maxWidth, taskbarconfig::maxbuttonsize, taskbarconfig::maxbuttonsize_default);
    buttons->add_child(new settings_widget(tr("Maximum button width"), "", maxWidth));

    auto *elsewhere = new QComboBox;
    elsewhere->addItem(tr("Hide"), QString::fromLatin1(taskbarconfig::elsewhere_hide));
    elsewhere->addItem(tr("Show on pinned apps"), QString::fromLatin1(taskbarconfig::elsewhere_pins));
    elsewhere->addItem(tr("Always show"), QString::fromLatin1(taskbarconfig::elsewhere_show));
    binder->bind(elsewhere, taskbarconfig::elsewhere, QString::fromLatin1(taskbarconfig::elsewhere_default),
                 SettingsBinder::item_data(elsewhere));
    buttons->add_child(new settings_widget(tr("Windows on other workspaces"),
                                           tr("Clicking one switches to its workspace"), elsewhere));
    page->add_child(buttons);

    auto *pins = new settings_widget_group(tr("Pinned apps"));
    auto *openPins = new QComboBox;
    openPins->addItem(tr("Keep separate from windows"), QString::fromLatin1(taskbarconfig::openpins_separate));
    openPins->addItem(tr("Open in place"), QString::fromLatin1(taskbarconfig::openpins_inplace));
    openPins->addItem(tr("Move after the pins"), QString::fromLatin1(taskbarconfig::openpins_slide));
    pins->add_child(new settings_widget(tr("When opened"),
                                        tr("Where a pinned app's windows go, or keep pins as plain launchers"),
                                        openPins));

    auto *separator = new QCheckBox;
    const auto updateSeparate = [openPins, separator, elsewhere] {
        const bool separate = openPins->currentData() == QLatin1String(taskbarconfig::openpins_separate);
        separator->setEnabled(separate);
        // Plain launchers don't show any windows.
        auto *model = qobject_cast<QStandardItemModel *>(elsewhere->model());
        model->item(elsewhere->findData(QString::fromLatin1(taskbarconfig::elsewhere_pins)))->setEnabled(!separate);
    };
    connect(openPins, &QComboBox::currentIndexChanged, separator, updateSeparate);
    updateSeparate();
    binder->bind(openPins, taskbarconfig::openpins, QString::fromLatin1(taskbarconfig::openpins_default),
                 SettingsBinder::item_data(openPins));
    binder->bind(separator, taskbarconfig::separator, taskbarconfig::separator_default);
    pins->add_child(new settings_widget(tr("Separator"), tr("Between separate pinned apps and the windows"),
                                        separator));
    page->add_child(pins);

    auto *previewGroup = new settings_widget_group(tr("Previews"));
    auto *previews = new QCheckBox;
    binder->bind(previews, taskbarconfig::showpreviews, taskbarconfig::showpreviews_default);
    previewGroup->add_child(new settings_widget(
        tr("Window previews"), tr("Show live previews when hovering a button, instead of just a grouped icon's titles"),
        previews));

    auto *previewSize = new QSpinBox;
    previewSize->setRange(100, 800);
    previewSize->setSuffix(tr(" px"));
    previewSize->setEnabled(previews->isChecked());
    connect(previews, &QCheckBox::toggled, previewSize, &QWidget::setEnabled);
    binder->bind(previewSize, taskbarconfig::previewsize, taskbarconfig::previewsize_default);
    previewGroup->add_child(new settings_widget(tr("Preview size"), tr("Maximum width of the window preview"),
                                                previewSize));
    page->add_child(previewGroup);

    return page;
}
