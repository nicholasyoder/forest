// SPDX-License-Identifier: LGPL-3.0-or-later

#include "batterysettings.h"
#include "batteryconfig.h"

#include "miscutills.h"
#include "settingsbinder.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QSpinBox>
#include <QStandardItemModel>

namespace {

void checkLogin1Can(QObject *ctx, QComboBox *combo, int rowIndex, const QString &method) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.login1"),
        QStringLiteral("/org/freedesktop/login1"),
        QStringLiteral("org.freedesktop.login1.Manager"),
        QStringLiteral("Can") + method);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg), ctx);
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, combo,
                     [combo, rowIndex](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        w->deleteLater();
        if (!reply.isValid())
            return;
        const QString ans = reply.value();
        const bool supported = (ans == QLatin1String("yes") || ans == QLatin1String("challenge"));
        if (auto *model = qobject_cast<QStandardItemModel *>(combo->model())) {
            if (QStandardItem *item = model->item(rowIndex))
                item->setEnabled(supported);
        }
    });
}

} // namespace

QList<settings_page *> BatterySettings::pages() {
    auto *page = new settings_page(batteryconfig::path, tr("Battery Monitor"),
                                   QStringLiteral("battery"));
    page->set_keywords({
        QStringLiteral("battery"), QStringLiteral("power"), QStringLiteral("charge"),
        QStringLiteral("low"), QStringLiteral("critical"), QStringLiteral("suspend"),
        QStringLiteral("hibernate"), QStringLiteral("mouse"), QStringLiteral("keyboard"),
        QStringLiteral("peripheral"), QStringLiteral("upower"), QStringLiteral("panel")
    });

    auto *binder = new SettingsBinder(QStringLiteral("Forest"), QStringLiteral("Forest"),
                                      QString(), this);
    binder->set_callback([] {
        miscutills::call_dbus(QStringLiteral("forest/panel/reloadappletsettings"),
                              {QString::fromLatin1(batteryconfig::path)});
    });
    connect(page, &settings_page::opened, binder, &SettingsBinder::load);

    auto *displayGroup = new settings_widget_group(tr("Display"));
    page->add_child(displayGroup);

    auto *peripheralsCheck = new QCheckBox;
    binder->bind(peripheralsCheck, QLatin1String(batteryconfig::show_peripherals),
                 batteryconfig::show_peripherals_default);
    displayGroup->add_child(new settings_widget(
        tr("Show peripheral batteries"),
        tr("Include mice, keyboards, headsets and other battery-powered devices"),
        peripheralsCheck));

    auto *alertsGroup = new settings_widget_group(tr("Low battery alerts"));
    page->add_child(alertsGroup);

    auto *lowNotifyCheck = new QCheckBox;
    binder->bind(lowNotifyCheck, QLatin1String(batteryconfig::low_notify_enabled),
                 batteryconfig::low_notify_enabled_default);
    alertsGroup->add_child(new settings_widget(
        tr("Notify when battery is low"),
        QString(),
        lowNotifyCheck));

    auto *lowSpin = new QSpinBox;
    lowSpin->setRange(5, 50);
    lowSpin->setSuffix(QStringLiteral("%"));
    binder->bind(lowSpin, QLatin1String(batteryconfig::low_threshold),
                 batteryconfig::low_threshold_default);
    alertsGroup->add_child(new settings_widget(
        tr("Low battery threshold"),
        QString(),
        lowSpin));

    auto *criticalSpin = new QSpinBox;
    criticalSpin->setRange(2, 30);
    criticalSpin->setSuffix(QStringLiteral("%"));
    binder->bind(criticalSpin, QLatin1String(batteryconfig::critical_threshold),
                 batteryconfig::critical_threshold_default);
    alertsGroup->add_child(new settings_widget(
        tr("Critical battery threshold"),
        QString(),
        criticalSpin));

    auto *actionCombo = new QComboBox;
    actionCombo->addItem(tr("Notify only"), QLatin1String(batteryconfig::action_notify));
    actionCombo->addItem(tr("Suspend"), QLatin1String(batteryconfig::action_suspend));
    actionCombo->addItem(tr("Hibernate"), QLatin1String(batteryconfig::action_hibernate));
    binder->bind(actionCombo, QLatin1String(batteryconfig::critical_action),
                 QLatin1String(batteryconfig::critical_action_default),
                 SettingsBinder::item_data(actionCombo));
    alertsGroup->add_child(new settings_widget(
        tr("Critical battery action"),
        tr("Taken 30 seconds after the system battery reaches the critical threshold"),
        actionCombo));

    auto syncLowRow = [=] {
        lowSpin->setVisible(lowNotifyCheck->isChecked());
    };
    connect(lowNotifyCheck, &QCheckBox::toggled, this, syncLowRow);

    connect(lowSpin, &QSpinBox::valueChanged, this, [=](int val) {
        if (criticalSpin->value() >= val)
            criticalSpin->setValue(qMax(criticalSpin->minimum(), val - 1));
    });
    connect(criticalSpin, &QSpinBox::valueChanged, this, [=](int val) {
        if (lowNotifyCheck->isChecked() && lowSpin->value() <= val)
            lowSpin->setValue(qMin(lowSpin->maximum(), val + 1));
    });

    connect(page, &settings_page::opened, this, [this, actionCombo] {
        checkLogin1Can(this, actionCombo, 1, QStringLiteral("Suspend"));
        checkLogin1Can(this, actionCombo, 2, QStringLiteral("Hibernate"));
    });

    binder->load();
    syncLowRow();
    return {page};
}
