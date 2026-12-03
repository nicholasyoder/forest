// SPDX-License-Identifier: LGPL-3.0-or-later

#include "clipboardsettings.h"
#include "clipboardconfig.h"

#include "settingsbinder.h"

#include <QCheckBox>
#include <QPushButton>

QList<settings_page *> ClipboardSettings::pages() {
    auto *page = new settings_page(QLatin1String(clipboardconfig::applet_settings_path),
                                   tr("Clipboard Manager"),
                                   QStringLiteral("edit-paste"));
    page->set_keywords({
        QStringLiteral("clipboard"), QStringLiteral("panel"), QStringLiteral("popup")
    });

    auto *binder = SettingsBinder::for_applet(QLatin1String(clipboardconfig::settings_app),
                                              QLatin1String(clipboardconfig::applet_settings_path),
                                              this);
    connect(page, &settings_page::opened, binder, &SettingsBinder::load);

    auto *panelGroup = new settings_widget_group(tr("Panel"));
    page->add_child(panelGroup);

    auto *hideEmptyCheck = new QCheckBox;
    binder->bind(hideEmptyCheck, QLatin1String(clipboardconfig::hide_when_empty),
                 clipboardconfig::hide_when_empty_default);
    panelGroup->add_child(new settings_widget(tr("Hide icon when empty"), QString(), hideEmptyCheck));

    auto *serviceGroup = new settings_widget_group;
    page->add_child(serviceGroup);

    auto *openHistoryBtn = new QPushButton(tr("History Settings"));
    connect(openHistoryBtn, &QPushButton::clicked, page, [page] {
        emit page->open_requested(QLatin1String(clipboardconfig::service_settings_path));
    });
    serviceGroup->add_child(new settings_widget(
        tr("Clipboard History"),
        tr("History size, persistence, and image capture"),
        openHistoryBtn));

    binder->load();
    return {page};
}
