// SPDX-License-Identifier: LGPL-3.0-or-later

#include "clipboardservicesettings.h"
#include "clipboardconfig.h"
#include "settingsbinder.h"

#include <QCheckBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QPushButton>
#include <QSpinBox>

ClipboardServiceSettings::ClipboardServiceSettings(QObject *parent) : QObject(parent) {
    m_page = new settings_page(QLatin1String(clipboardconfig::service_settings_path),
                               tr("Clipboard"),
                               QStringLiteral("edit-paste"),
                               10);
    m_page->set_keywords({
        QStringLiteral("clipboard"), QStringLiteral("history"), QStringLiteral("copy"),
        QStringLiteral("paste"), QStringLiteral("images"), QStringLiteral("persist")
    });

    auto *binder = new SettingsBinder(QStringLiteral("Forest"),
                                      QLatin1String(clipboardconfig::settings_app),
                                      QString(), this);
    binder->set_callback([] {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QLatin1String(clipboardconfig::dbus_service),
            QLatin1String(clipboardconfig::dbus_path),
            QLatin1String(clipboardconfig::dbus_interface),
            QStringLiteral("reloadSettings"));
        QDBusConnection::sessionBus().asyncCall(msg);
    });
    connect(m_page, &settings_page::opened, binder, &SettingsBinder::load);

    auto *historyGroup = new settings_widget_group(tr("History"));
    m_page->add_child(historyGroup);

    auto *maxItemsSpin = new QSpinBox;
    maxItemsSpin->setRange(clipboardconfig::max_items_min, clipboardconfig::max_items_max);
    binder->bind(maxItemsSpin, QLatin1String(clipboardconfig::max_items),
                 clipboardconfig::max_items_default);
    historyGroup->add_child(new settings_widget(
        tr("Maximum history items"),
        tr("Pinned items are always kept"),
        maxItemsSpin));

    auto *persistCheck = new QCheckBox;
    binder->bind(persistCheck, QLatin1String(clipboardconfig::persist_on_exit),
                 clipboardconfig::persist_on_exit_default);
    historyGroup->add_child(new settings_widget(
        tr("Keep clipboard after app closes"), QString(), persistCheck));

    auto *saveHistoryCheck = new QCheckBox;
    binder->bind(saveHistoryCheck, QLatin1String(clipboardconfig::save_history),
                 clipboardconfig::save_history_default);
    historyGroup->add_child(new settings_widget(
        tr("Save history across restarts"),
        tr("Turning off deletes saved history"),
        saveHistoryCheck));

    auto *storeImagesCheck = new QCheckBox;
    binder->bind(storeImagesCheck, QLatin1String(clipboardconfig::store_images),
                 clipboardconfig::store_images_default);
    historyGroup->add_child(new settings_widget(
        tr("Save copied images"), QString(), storeImagesCheck));

    auto *maxSizeSpin = new QSpinBox;
    maxSizeSpin->setRange(clipboardconfig::max_item_size_mb_min, clipboardconfig::max_item_size_mb_max);
    maxSizeSpin->setSuffix(QStringLiteral(" MB"));
    binder->bind(maxSizeSpin, QLatin1String(clipboardconfig::max_item_size_mb),
                 clipboardconfig::max_item_size_mb_default);
    historyGroup->add_child(new settings_widget(
        tr("Maximum item size"), QString(), maxSizeSpin));

    auto *ignoreWhitespaceCheck = new QCheckBox;
    binder->bind(ignoreWhitespaceCheck, QLatin1String(clipboardconfig::ignore_whitespace),
                 clipboardconfig::ignore_whitespace_default);
    historyGroup->add_child(new settings_widget(
        tr("Ignore blank text"), QString(), ignoreWhitespaceCheck));

    auto *actionsGroup = new settings_widget_group;
    m_page->add_child(actionsGroup);

    auto *clearBtn = new QPushButton(tr("Clear History"));
    connect(clearBtn, &QPushButton::clicked, this, [] {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QLatin1String(clipboardconfig::dbus_service),
            QLatin1String(clipboardconfig::dbus_path),
            QLatin1String(clipboardconfig::dbus_interface),
            QStringLiteral("clear"));
        QDBusConnection::sessionBus().asyncCall(msg);
    });
    actionsGroup->add_child(new settings_widget(
        tr("Clear clipboard history"),
        tr("Keeps pinned items"),
        clearBtn));

    binder->load();
}
