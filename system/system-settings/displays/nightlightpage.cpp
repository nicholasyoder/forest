// SPDX-License-Identifier: LGPL-3.0-or-later

#include "nightlightpage.h"
#include "nightlightmath.h"
#include "settingsbinder.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLocale>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyle>
#include <QTime>

namespace {

constexpr int kTempStep = nightlightconfig::temp_step;
constexpr int kMinStep = nightlightconfig::min_temp / kTempStep;
constexpr int kMaxStep = nightlightconfig::max_temp / kTempStep;
constexpr int kPreviewThrottleMs = 35;
constexpr int kPreviewKeepaliveMs = 3000;
constexpr int kStatusRefreshMs = 15000;

} // namespace

class TempSlider : public QWidget {
    Q_OBJECT

public:
    explicit TempSlider(QWidget *parent = nullptr) : QWidget(parent) {
        QHBoxLayout *layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(10);

        slider = new QSlider(Qt::Horizontal);
        slider->setObjectName("nightLightTempSlider");
        slider->setRange(kMinStep, kMaxStep);
        slider->setSingleStep(1);
        slider->setPageStep(5);
        slider->setMinimumWidth(220);

        valueLabel = new QLabel;
        valueLabel->setObjectName("nightLightTempValue");
        valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        valueLabel->setMinimumWidth(52);

        layout->addWidget(slider, 1);
        layout->addWidget(valueLabel);

        connect(slider, &QSlider::sliderPressed, this, [this] {
            dragging = true;
            emit previewChanged(kelvin());
        });
        connect(slider, &QSlider::sliderMoved, this, [this](int step) {
            updateLabel(step * kTempStep);
            emit previewChanged(step * kTempStep);
        });
        connect(slider, &QSlider::sliderReleased, this, [this] {
            dragging = false;
            updateLabel(kelvin());
            emit valueCommitted(kelvin());
            emit previewFinished();
        });
        connect(slider, &QSlider::valueChanged, this, [this](int step) {
            updateLabel(step * kTempStep);
            if (!dragging)
                emit valueCommitted(step * kTempStep);
        });

        setKelvin(nightlightconfig::max_temp);
    }

    int kelvin() const { return slider->value() * kTempStep; }

    void setKelvin(int k) {
        const int clamped = std::clamp(k, nightlightconfig::min_temp, nightlightconfig::max_temp);
        const int step = qRound(double(clamped) / kTempStep);
        const QSignalBlocker blocker(slider);
        slider->setValue(step);
        updateLabel(step * kTempStep);
    }

signals:
    void previewChanged(int kelvin);
    void previewFinished();
    void valueCommitted(int kelvin);

protected:
    void hideEvent(QHideEvent *event) override {
        if (dragging) {
            dragging = false;
            emit previewFinished();
        }
        QWidget::hideEvent(event);
    }

private:
    void updateLabel(int k) {
        valueLabel->setText(QStringLiteral("%1 K").arg(k));
    }

    QSlider *slider = nullptr;
    QLabel *valueLabel = nullptr;
    bool dragging = false;
};

NightLightPage::NightLightPage() {
    settings_item = new settings_page("displays/night-light", tr("Night Light"),
                                      "preferences-desktop-display-color", 10);
    settings_item->set_keywords({
        "night", "light", "color", "colour", "temperature", "warm", "blue",
        "filter", "kelvin", "schedule", "screen", "display", "gamma", "tint"
    });

    binder = new SettingsBinder("Forest", "Forest", QLatin1String(nightlightconfig::group), this);
    binder->set_callback([this] { callService("reload"); });

    enabledCheck = new QCheckBox;
    binder->bind(enabledCheck, QLatin1String(nightlightconfig::enabled), nightlightconfig::enabled_default);

    statusState = new QLabel;
    statusState->setObjectName("displaysStatusState");
    statusDetail = new QLabel;
    statusDetail->setObjectName("displaysStatusDetail");
    QWidget *statusRow = new QWidget;
    QHBoxLayout *statusLayout = new QHBoxLayout(statusRow);
    statusLayout->setContentsMargins(0, 0, 0, 0);
    statusLayout->addWidget(statusState);
    statusLayout->addWidget(statusDetail);

    modeCombo = new QComboBox;
    modeCombo->addItem(tr("Scheduled"), QLatin1String(nightlightconfig::mode_schedule));
    modeCombo->addItem(tr("Always on"), QLatin1String(nightlightconfig::mode_always));
    binder->bind(modeCombo, QLatin1String(nightlightconfig::mode),
                 QLatin1String(nightlightconfig::mode_default), SettingsBinder::item_data(modeCombo));

    settings_widget_group *generalGroup = new settings_widget_group;
    settings_item->add_child(generalGroup);
    generalGroup->add_child(new settings_widget(tr("Enable Night Light"),
        tr("Shift screen colors warmer to reduce eye strain at night"), enabledCheck));
    generalGroup->add_child(new settings_widget(tr("Status"), "", statusRow));
    generalGroup->add_child(new settings_widget(tr("Mode"), "", modeCombo));

    nightTempSlider = new TempSlider;
    dayTempSlider = new TempSlider;

    binder->bind_custom(nightTempSlider, &TempSlider::valueCommitted,
        [this](QSettings &s) {
            nightTempSlider->setKelvin(
                s.value(QLatin1String(nightlightconfig::night_temp), nightlightconfig::night_temp_default).toInt());
        },
        [this](QSettings &s) {
            s.setValue(QLatin1String(nightlightconfig::night_temp), nightTempSlider->kelvin());
        });
    binder->bind_custom(dayTempSlider, &TempSlider::valueCommitted,
        [this](QSettings &s) {
            dayTempSlider->setKelvin(
                s.value(QLatin1String(nightlightconfig::day_temp), nightlightconfig::day_temp_default).toInt());
        },
        [this](QSettings &s) {
            s.setValue(QLatin1String(nightlightconfig::day_temp), dayTempSlider->kelvin());
        });

    connect(nightTempSlider, &TempSlider::previewChanged, this, &NightLightPage::onPreviewMoved);
    connect(nightTempSlider, &TempSlider::previewFinished, this, &NightLightPage::onPreviewFinished);
    connect(dayTempSlider, &TempSlider::previewChanged, this, &NightLightPage::onPreviewMoved);
    connect(dayTempSlider, &TempSlider::previewFinished, this, &NightLightPage::onPreviewFinished);

    settings_widget_group *tempGroup = new settings_widget_group(tr("Color temperature"));
    settings_item->add_child(tempGroup);
    tempGroup->add_child(new settings_widget(tr("Night temperature"),
        tr("Lower values are warmer (drag to preview)"), nightTempSlider));
    tempGroup->add_child(new settings_widget(tr("Day temperature"),
        tr("Default 6500 K leaves daylight colors unchanged"), dayTempSlider));

    startTimeEdit = new QTimeEdit;
    endTimeEdit = new QTimeEdit;
    auto bindTime = [this](QTimeEdit *edit, const char *key, const char *fallback) {
        binder->bind_custom(edit, &QTimeEdit::timeChanged,
            [edit, key, fallback](QSettings &s) {
                const QSignalBlocker blocker(edit);
                QTime t = QTime::fromString(s.value(QLatin1String(key), QLatin1String(fallback)).toString(),
                                            QStringLiteral("HH:mm"));
                if (!t.isValid())
                    t = QTime::fromString(QLatin1String(fallback), QStringLiteral("HH:mm"));
                edit->setTime(t);
            },
            [edit, key](QSettings &s) {
                s.setValue(QLatin1String(key), edit->time().toString(QStringLiteral("HH:mm")));
            });
    };
    bindTime(startTimeEdit, nightlightconfig::start_time, nightlightconfig::start_time_default);
    bindTime(endTimeEdit, nightlightconfig::end_time, nightlightconfig::end_time_default);

    transitionSpin = new QSpinBox;
    transitionSpin->setRange(0, nightlightconfig::max_transition_minutes);
    transitionSpin->setSuffix(tr(" min"));
    transitionSpin->setSpecialValueText(tr("Instant"));
    binder->bind(transitionSpin, QLatin1String(nightlightconfig::transition_minutes),
                 nightlightconfig::transition_minutes_default);

    settings_widget_group *scheduleGroup = new settings_widget_group(tr("Schedule"));
    settings_item->add_child(scheduleGroup);
    scheduleGroup->add_child(new settings_widget(tr("Turn on at"), "", startTimeEdit));
    scheduleGroup->add_child(new settings_widget(tr("Turn off at"), "", endTimeEdit));
    scheduleGroup->add_child(new settings_widget(tr("Transition duration"),
        tr("Time to fade smoothly between day and night temperatures"), transitionSpin));

    QLabel *hotkeyNote = new QLabel(
        tr("Night Light can be toggled with a keyboard shortcut under Input & Hotkeys → Hotkeys."));
    hotkeyNote->setObjectName("settingsNoteLabel");
    hotkeyNote->setWordWrap(true);
    settings_item->add_child(new settings_widget("", "", hotkeyNote, true));

    connect(enabledCheck, &QCheckBox::toggled, this, &NightLightPage::updateVisibility);
    connect(modeCombo, &QComboBox::currentIndexChanged, this, &NightLightPage::updateVisibility);
    connect(nightTempSlider, &TempSlider::valueCommitted, this, &NightLightPage::updateStatus);
    connect(dayTempSlider, &TempSlider::valueCommitted, this, &NightLightPage::updateStatus);
    connect(startTimeEdit, &QTimeEdit::timeChanged, this, &NightLightPage::updateStatus);
    connect(endTimeEdit, &QTimeEdit::timeChanged, this, &NightLightPage::updateStatus);
    connect(transitionSpin, &QSpinBox::valueChanged, this, &NightLightPage::updateStatus);

    previewThrottle.setSingleShot(true);
    previewThrottle.setInterval(kPreviewThrottleMs);
    connect(&previewThrottle, &QTimer::timeout, this, [this] {
        if (previewing && pendingPreviewTemp > 0) {
            previewTemp = pendingPreviewTemp;
            pendingPreviewTemp = -1;
            callService("preview", {previewTemp});
            updateStatus();
        }
    });

    previewKeepalive.setInterval(kPreviewKeepaliveMs);
    connect(&previewKeepalive, &QTimer::timeout, this, [this] {
        if (previewing)
            callService("preview", {previewTemp});
    });

    statusTimer.setInterval(kStatusRefreshMs);
    connect(&statusTimer, &QTimer::timeout, this, [this] {
        if (!enabledCheck->isVisible()) {
            statusTimer.stop();
            return;
        }
        updateStatus();
    });

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(QLatin1String(nightlightconfig::dbus_service), QLatin1String(nightlightconfig::dbus_path),
                QLatin1String(nightlightconfig::dbus_interface), QStringLiteral("stateChanged"),
                this, SLOT(onServiceStateChanged(int, bool, bool)));

    auto *watcher = new QDBusServiceWatcher(QLatin1String(nightlightconfig::dbus_service), bus,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &NightLightPage::queryServiceState);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this] {
        serviceReachable = false;
        updateStatus();
    });

    connect(settings_item, &settings_page::opened, this, [this] {
        binder->load();
        updateVisibility();
        queryServiceState();
        statusTimer.start();
    });

    binder->load();
    updateVisibility();
}

NightLightPage::~NightLightPage() {
    if (previewing)
        callService("stopPreview");
}

NightLightConfig NightLightPage::currentConfig() const {
    NightLightConfig cfg;
    cfg.enabled = enabledCheck->isChecked();
    cfg.mode = modeCombo->currentData().toString();
    cfg.nightTemp = nightTempSlider->kelvin();
    cfg.dayTemp = dayTempSlider->kelvin();
    cfg.startTime = startTimeEdit->time();
    cfg.endTime = endTimeEdit->time();
    cfg.transitionMinutes = transitionSpin->value();
    return cfg;
}

void NightLightPage::updateVisibility() {
    const bool on = enabledCheck->isChecked();
    const bool scheduled = modeCombo->currentData().toString() == QLatin1String(nightlightconfig::mode_schedule);

    modeCombo->setEnabled(on);
    nightTempSlider->setEnabled(on);
    dayTempSlider->setEnabled(on);
    startTimeEdit->setEnabled(on);
    endTimeEdit->setEnabled(on);
    transitionSpin->setEnabled(on);

    dayTempSlider->setVisible(scheduled);
    startTimeEdit->setVisible(scheduled);
    endTimeEdit->setVisible(scheduled);
    transitionSpin->setVisible(scheduled);

    updateStatus();
}

void NightLightPage::updateStatus() {
    auto show = [this](const QString &status, const QString &state, const QString &detail = QString()) {
        statusState->setText(state);
        statusDetail->setText(detail.isEmpty() ? QString() : QStringLiteral("· ") + detail);
        statusDetail->setVisible(!detail.isEmpty());
        if (statusState->property("status").toString() == status)
            return;
        statusState->setProperty("status", status);
        statusState->style()->unpolish(statusState);
        statusState->style()->polish(statusState);
    };

    if (!serviceReachable) {
        show(QStringLiteral("waiting"), tr("Waiting for Night Light service…"));
        return;
    }
    if (!serviceSupported) {
        show(QStringLiteral("viewonly"), tr("Unavailable"),
             tr("compositor does not support gamma control"));
        return;
    }
    if (previewing) {
        show(QStringLiteral("unsaved"), tr("Previewing"), QStringLiteral("%1 K").arg(previewTemp));
        return;
    }

    const NightLightConfig cfg = currentConfig();
    const nightlightmath::ScheduleState st = nightlightmath::evaluateSchedule(cfg, QTime::currentTime());
    const auto fmtTime = [](const QTime &t) { return QLocale().toString(t, QLocale::ShortFormat); };

    switch (st.phase) {
    case nightlightmath::Phase::Off:
        show(QStringLiteral("inactive"), tr("Off"));
        break;
    case nightlightmath::Phase::AlwaysOn:
        show(QStringLiteral("active"), tr("Active"), QStringLiteral("%1 K").arg(st.temperature));
        break;
    case nightlightmath::Phase::Night:
        show(QStringLiteral("active"), tr("Active"),
             st.nextChange.isValid()
                 ? tr("%1 K, cools at %2").arg(st.temperature).arg(fmtTime(st.nextChange))
                 : QStringLiteral("%1 K").arg(st.temperature));
        break;
    case nightlightmath::Phase::TransitionToNight:
        show(QStringLiteral("active"), tr("Warming"),
             tr("%1 K, reaches %2 K at %3").arg(st.temperature).arg(cfg.nightTemp).arg(fmtTime(st.nextChange)));
        break;
    case nightlightmath::Phase::TransitionToDay:
        show(QStringLiteral("active"), tr("Cooling"),
             tr("%1 K, reaches %2 K at %3").arg(st.temperature).arg(cfg.dayTemp).arg(fmtTime(st.nextChange)));
        break;
    case nightlightmath::Phase::Day: {
        const QString status = st.temperature < nightlightconfig::max_temp
            ? QStringLiteral("active") : QStringLiteral("inactive");
        show(status, tr("Daytime"),
             st.nextChange.isValid()
                 ? tr("%1 K, warms at %2").arg(st.temperature).arg(fmtTime(st.nextChange))
                 : QStringLiteral("%1 K").arg(st.temperature));
        break;
    }
    }
}

void NightLightPage::onPreviewMoved(int kelvin) {
    const bool starting = !previewing;
    previewing = true;
    if (starting) {
        previewTemp = kelvin;
        callService("preview", {kelvin});
        previewKeepalive.start();
        updateStatus();
        return;
    }
    pendingPreviewTemp = kelvin;
    if (!previewThrottle.isActive())
        previewThrottle.start();
}

void NightLightPage::onPreviewFinished() {
    previewThrottle.stop();
    previewKeepalive.stop();
    pendingPreviewTemp = -1;
    if (!previewing)
        return;
    previewing = false;
    // Flush any saved slider value before ending preview so releasing doesn't briefly flash the old temp.
    binder->flush();
    callService("stopPreview");
    updateStatus();
}

void NightLightPage::onServiceStateChanged(int temperature, bool enabled, bool supported) {
    serviceReachable = true;
    serviceTemp = temperature;
    serviceSupported = supported;

    // Reflect external toggles (e.g. from the Night Light hotkey) without re-saving.
    if (enabledCheck->isChecked() != enabled) {
        const QSignalBlocker blocker(enabledCheck);
        enabledCheck->setChecked(enabled);
        updateVisibility();
        return;
    }
    updateStatus();
}

void NightLightPage::queryServiceState() {
    auto query = [this](const QString &method, auto onReply) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QLatin1String(nightlightconfig::dbus_service),
            QLatin1String(nightlightconfig::dbus_path),
            QLatin1String(nightlightconfig::dbus_interface),
            method);
        auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, onReply](QDBusPendingCallWatcher *w) {
            w->deleteLater();
            const QDBusMessage reply = w->reply();
            if (reply.type() == QDBusMessage::ErrorMessage) {
                serviceReachable = false;
                updateStatus();
                return;
            }
            serviceReachable = true;
            onReply(reply);
            updateStatus();
        });
    };

    query(QStringLiteral("supported"), [this](const QDBusMessage &r) {
        serviceSupported = r.arguments().value(0).toBool();
    });
    query(QStringLiteral("currentTemperature"), [this](const QDBusMessage &r) {
        serviceTemp = r.arguments().value(0).toInt();
    });
}

void NightLightPage::callService(const QString &method, const QVariantList &args) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(nightlightconfig::dbus_service),
        QLatin1String(nightlightconfig::dbus_path),
        QLatin1String(nightlightconfig::dbus_interface),
        method);
    msg.setArguments(args);
    QDBusConnection::sessionBus().asyncCall(msg);
}

#include "nightlightpage.moc"
