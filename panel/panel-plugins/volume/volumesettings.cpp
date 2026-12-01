// SPDX-License-Identifier: LGPL-3.0-or-later

#include "volumesettings.h"

#include <QCheckBox>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QSet>
#include <QSignalBlocker>
#include <QSpinBox>

#include "listwidget.h"
#include "miscutills.h"
#include "settingsbinder.h"
#include "volumeconfig.h"
#include "volumestate.h"

namespace {

void bindHiddenList(SettingsBinder *binder, ListWidget *listWidget, const char *key) {
    binder->bind_custom(listWidget, &QListWidget::itemChanged,
        [listWidget, key](QSettings &settings) {
            const QStringList list = settings.value(QLatin1String(key)).toStringList();
            const QSet<QString> hidden(list.cbegin(), list.cend());
            for (int i = 0; i < listWidget->count(); ++i) {
                QListWidgetItem *item = listWidget->item(i);
                const QString name = item->data(Qt::UserRole).toString();
                item->setCheckState(hidden.contains(name) ? Qt::Unchecked : Qt::Checked);
            }
        },
        [listWidget, key](QSettings &settings) {
            const QStringList prev = settings.value(QLatin1String(key)).toStringList();
            QSet<QString> hidden(prev.cbegin(), prev.cend());
            for (int i = 0; i < listWidget->count(); ++i) {
                QListWidgetItem *item = listWidget->item(i);
                const QString name = item->data(Qt::UserRole).toString();
                if (item->checkState() == Qt::Checked)
                    hidden.remove(name);
                else
                    hidden.insert(name);
            }
            QStringList sorted(hidden.cbegin(), hidden.cend());
            sorted.sort();
            settings.setValue(QLatin1String(key), sorted);
        });
}

void populateDeviceList(ListWidget *listWidget, const QList<volume::VolumeDevice> &devices) {
    QSignalBlocker blocker(listWidget);
    listWidget->clear();
    for (const volume::VolumeDevice &dev : devices) {
        auto *item = new QListWidgetItem(dev.displayName());
        item->setData(Qt::UserRole, dev.name);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
        listWidget->addItem(item);
    }
}

} // namespace

QList<settings_page *> VolumeSettings::pages() {
    auto *page = new settings_page(volumeconfig::path, tr("Volume Control"), QStringLiteral("preferences-sound"));
    page->set_keywords({
        QStringLiteral("sound"), QStringLiteral("audio"), QStringLiteral("pulse"),
        QStringLiteral("pipewire"), QStringLiteral("mixer"), QStringLiteral("volume"),
        QStringLiteral("device"), QStringLiteral("speaker"), QStringLiteral("headphone"),
        QStringLiteral("microphone"), QStringLiteral("input"), QStringLiteral("output"),
        QStringLiteral("bluetooth"), QStringLiteral("hdmi")
    });

    auto *binder = new SettingsBinder(QStringLiteral("Forest"), QLatin1String(volumeconfig::settings_app),
                                      QString(), this);
    binder->set_callback([] {
        QDBusMessage reloadSvc = QDBusMessage::createMethodCall(
            QLatin1String(volumeconfig::dbus_service),
            QLatin1String(volumeconfig::dbus_path),
            QLatin1String(volumeconfig::dbus_interface),
            QStringLiteral("reloadSettings"));
        QDBusConnection::sessionBus().asyncCall(reloadSvc);
        miscutills::call_dbus(QStringLiteral("forest/panel/reloadappletsettings"),
                              {QString::fromLatin1(volumeconfig::path)});
    });

    auto *behavior = new settings_widget_group(tr("Behavior"));
    auto *stepSpin = new QSpinBox;
    stepSpin->setRange(volumeconfig::step_min, volumeconfig::step_max);
    stepSpin->setSuffix(QStringLiteral("%"));
    binder->bind(stepSpin, QLatin1String(volumeconfig::step), volumeconfig::step_default);
    behavior->add_child(new settings_widget(
        tr("Volume step"),
        tr("Change per volume key press or scroll notch"),
        stepSpin));

    auto *overdriveCheck = new QCheckBox;
    binder->bind(overdriveCheck, QLatin1String(volumeconfig::allow_overdrive), volumeconfig::allow_overdrive_default);
    behavior->add_child(new settings_widget(
        tr("Allow volume above 100%"),
        tr("Raise maximum volume to 150% (may distort audio)"),
        overdriveCheck));

    auto *showInputsCheck = new QCheckBox;
    binder->bind(showInputsCheck, QLatin1String(volumeconfig::show_inputs), volumeconfig::show_inputs_default);
    behavior->add_child(new settings_widget(
        tr("Show input devices"),
        tr("Include microphones and other capture devices in the popup"),
        showInputsCheck));
    page->add_child(behavior);

    auto *outputsGroup = new settings_widget_group(tr("Output devices in popup"));
    auto *sinkList = new ListWidget;
    bindHiddenList(binder, sinkList, volumeconfig::hidden_sinks);
    outputsGroup->add_child(new settings_widget(QString(), QString(), sinkList));
    page->add_child(outputsGroup);

    auto *inputsGroup = new settings_widget_group(tr("Input devices in popup"));
    auto *sourceList = new ListWidget;
    bindHiddenList(binder, sourceList, volumeconfig::hidden_sources);
    inputsGroup->add_child(new settings_widget(QString(), QString(), sourceList));
    page->add_child(inputsGroup);

    auto syncInputsVisible = [showInputsCheck, sourceList] {
        const bool shown = showInputsCheck->isChecked();
        sourceList->setVisible(shown);
        if (shown && sourceList->count() > 0) {
            // ListWidget computes row height only once visible.
            QTimer::singleShot(0, sourceList, [sourceList] {
                const int rowHeight = sourceList->sizeHintForRow(0);
                if (rowHeight > 0) {
                    const int h = sourceList->count() * rowHeight;
                    sourceList->setMinimumHeight(h);
                    sourceList->setMaximumHeight(h);
                }
            });
        }
    };
    connect(showInputsCheck, &QCheckBox::toggled, this, syncInputsVisible);

    connect(page, &settings_page::opened, this, [this, sinkList, sourceList, binder, syncInputsVisible] {
        binder->load();
        syncInputsVisible();

        QDBusMessage msg = QDBusMessage::createMethodCall(
            QLatin1String(volumeconfig::dbus_service),
            QLatin1String(volumeconfig::dbus_path),
            QLatin1String(volumeconfig::dbus_interface),
            QStringLiteral("getState"));
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, sinkList,
                [sinkList, sourceList, binder, syncInputsVisible](QDBusPendingCallWatcher *w) {
            QDBusPendingReply<QString> reply = *w;
            w->deleteLater();
            const volume::VolumeState state = reply.isValid()
                ? volume::fromJson(reply.value())
                : volume::VolumeState{};

            populateDeviceList(sinkList, state.sinks);
            populateDeviceList(sourceList, state.sources);
            binder->load();
            syncInputsVisible();
        });
    });

    binder->load();
    syncInputsVisible();
    return {page};
}
