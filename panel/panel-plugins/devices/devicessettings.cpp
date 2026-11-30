// SPDX-License-Identifier: LGPL-3.0-or-later

#include "devicessettings.h"
#include "devicesconfig.h"

#include "miscutills.h"
#include "mountitem.h"
#include "settingsbinder.h"

#include <QCheckBox>
#include <QPushButton>

QList<settings_page *> DevicesSettings::pages() {
    auto *page = new settings_page(devicesconfig::path, tr("Devices"),
                                   QStringLiteral("drive-removable-media"));
    page->set_keywords({
        QStringLiteral("devices"), QStringLiteral("drives"), QStringLiteral("mounts"),
        QStringLiteral("usb"), QStringLiteral("removable"), QStringLiteral("internal"),
        QStringLiteral("panel"), QStringLiteral("popup")
    });

    auto *binder = new SettingsBinder(QStringLiteral("Forest"), QStringLiteral("Forest"),
                                      QString(), this);
    binder->set_callback([] {
        miscutills::call_dbus(QStringLiteral("forest/panel/reloadappletsettings"),
                              {QString::fromLatin1(devicesconfig::path)});
    });
    connect(page, &settings_page::opened, binder, &SettingsBinder::load);

    auto *popupGroup = new settings_widget_group(tr("Popup"));
    page->add_child(popupGroup);

    auto *hideEmptyCheck = new QCheckBox;
    binder->bind(hideEmptyCheck, QLatin1String(devicesconfig::hide_when_empty),
                 devicesconfig::hide_when_empty_default);
    popupGroup->add_child(new settings_widget(
        tr("Hide icon when empty"),
        tr("Only show the Devices icon in the panel when drives or saved shares are available"),
        hideEmptyCheck));

    auto *showInternalCheck = new QCheckBox;
    binder->bind(showInternalCheck, QLatin1String(devicesconfig::show_internal),
                 devicesconfig::show_internal_default);
    popupGroup->add_child(new settings_widget(
        tr("Show internal drives"),
        tr("Include internal partitions and the system disk in the panel popup"),
        showInternalCheck));

    auto *mountsGroup = new settings_widget_group;
    page->add_child(mountsGroup);

    auto *openMountsBtn = new QPushButton(tr("Mount Settings"));
    connect(openMountsBtn, &QPushButton::clicked, page, [page] {
        emit page->open_requested(QLatin1String(mounts::settings_path));
    });
    mountsGroup->add_child(new settings_widget(
        tr("Drives & Network Shares"),
        tr("Configure drive mount points, remount at login, and saved network shares"),
        openMountsBtn));

    binder->load();
    return {page};
}
