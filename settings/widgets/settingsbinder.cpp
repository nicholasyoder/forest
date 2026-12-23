// SPDX-License-Identifier: LGPL-3.0-or-later

#include "settingsbinder.h"
#include "colorbutton.h"
#include "forestbus.h"
#include "colorconfig.h"
#include "panelconfig.h"
#include "settingsrow.h"

#include <QAbstractButton>
#include <QComboBox>
#include <QCoreApplication>
#include <QDebug>
#include <QMetaProperty>

namespace {

const int typed_delay = 500;
const int saved_ms = 1000;
const int error_ms = 3000;

bool saves_immediately(QWidget *widget){
    if (qobject_cast<QAbstractButton*>(widget)) return true;
    QComboBox *combo = qobject_cast<QComboBox*>(widget);
    return combo && !combo->isEditable();
}

}

SettingsBinder::SettingsBinder(const QString &organization, const QString &application,
                               const QString &group, QObject *parent)
    : QObject(parent), organization(organization), application(application), group(group)
{
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &SettingsBinder::flush);
    // Closing the window mid-debounce would drop the edit.
    connect(qApp, &QCoreApplication::aboutToQuit, this, &SettingsBinder::flush);
}

SettingsBinder *SettingsBinder::for_applet(const QString &applet_id, QObject *parent, const QString &application){
    auto *binder = new SettingsBinder(QStringLiteral("Forest"),
                                      application.isEmpty() ? panelconfig::instanceSettings(applet_id) : application,
                                      QString(), parent);
    binder->set_callback([applet_id]{
        forestbus::callAsync(forestbus::panel, QStringLiteral("reloadapplet"), {applet_id});
    });
    return binder;
}

void SettingsBinder::bind(QWidget *widget, const QString &key, const QVariant &default_value,
                          const Converter &converter){
    QMetaProperty prop = widget->metaObject()->userProperty();
    if (!prop.isValid() || !prop.hasNotifySignal()) {
        qWarning() << "SettingsBinder: no notifying USER property on" << widget;
        return;
    }
    Converter effective = converter;
    if (!effective.to_widget && !effective.to_stored && prop.metaType().id() == QMetaType::QColor) {
        const QColor fallback = default_value.value<QColor>();
        effective = {
            [fallback](const QVariant &stored){ return QVariant(colorconfig::parse(stored, fallback)); },
            [](const QVariant &shown){ return QVariant(shown.value<QColor>().name(QColor::HexArgb)); },
        };
    }
    bindings[widget] = {key, default_value, effective};
    QMetaMethod slot = metaObject()->method(metaObject()->indexOfSlot("control_changed()"));
    connect(widget, prop.notifySignal(), this, slot);
    connect(widget, &QObject::destroyed, this, [this, widget]{ bindings.remove(widget); });
}

void SettingsBinder::changed(QWidget *row, std::function<void(QSettings&)> write, bool immediate){
    if (loading) return;
    for (auto &entry : writers) {
        if (entry.first == row) {
            entry.second = std::move(write);
            schedule(immediate);
            return;
        }
    }
    writers.append({row, std::move(write)});
    schedule(immediate);
}

void SettingsBinder::bind_color(ColorButton *button, const QString &color_key,
                                const QColor &default_color, const QString &legacy_opacity_key){
    bind_custom(button, &ColorButton::colorChanged,
        [=](QSettings &settings){
            button->setColor(colorconfig::read(settings, color_key, default_color, legacy_opacity_key));
        },
        [=](QSettings &settings){
            colorconfig::write(settings, color_key, button->color(), legacy_opacity_key);
        });
}

SettingsBinder::Converter SettingsBinder::item_data(QComboBox *combo){
    QPointer<QComboBox> c(combo);
    return {
        // Values read from file are strings; findData won't match them against bool/int data.
        [c](const QVariant &stored){
            for (int i = 0; c && i < c->count(); i++) {
                QVariant value = stored;
                if (value.convert(c->itemData(i).metaType()) && value == c->itemData(i))
                    return QVariant(c->itemText(i));
            }
            return QVariant();
        },
        [c](const QVariant &text){ return c ? c->itemData(c->findText(text.toString())) : QVariant(); },
    };
}

SettingsBinder::Converter SettingsBinder::percent(){
    return {
        [](const QVariant &stored){ return QVariant(qRound(stored.toDouble() * 100)); },
        [](const QVariant &shown){ return QVariant(shown.toDouble() / 100); },
    };
}

QSettings *SettingsBinder::open_settings(){
    QSettings *settings = new QSettings(organization, application);
    if (!group.isEmpty()) settings->beginGroup(group);
    return settings;
}

void SettingsBinder::load(){
    flush();
    std::unique_ptr<QSettings> settings(open_settings());
    loading = true;
    for (auto it = bindings.cbegin(); it != bindings.cend(); ++it) {
        QMetaProperty prop = it.key()->metaObject()->userProperty();
        QVariant value = settings->value(it->key, it->default_value);
        if (it->converter.to_widget) value = it->converter.to_widget(value);
        // QSettings returns strings for values read from file.
        value.convert(prop.metaType());
        prop.write(it.key(), value);
    }
    for (auto it = custom_loads.cbegin(); it != custom_loads.cend(); ++it)
        it.value()(*settings);
    loading = false;
}

void SettingsBinder::control_changed(){
    QWidget *widget = qobject_cast<QWidget*>(sender());
    if (loading || !widget || !bindings.contains(widget)) return;
    if (!dirty.contains(widget)) dirty.append(widget);
    schedule(saves_immediately(widget));
}

void SettingsBinder::schedule(bool immediate){
    if (immediate)
        timer.start(0);
    else if (!(timer.isActive() && timer.interval() == 0))
        timer.start(typed_delay);
}

void SettingsBinder::flush(){
    timer.stop();
    if (dirty.isEmpty() && writers.isEmpty()) return;

    std::unique_ptr<QSettings> settings(open_settings());
    QList<QPointer<QWidget>> rows;
    foreach (const QPointer<QWidget> &widget, dirty) {
        if (!widget || !bindings.contains(widget)) continue;
        const Binding &binding = bindings[widget];
        QVariant value = widget->metaObject()->userProperty().read(widget);
        if (binding.converter.to_stored) value = binding.converter.to_stored(value);
        settings->setValue(binding.key, value);
        rows.append(widget);
    }
    for (const auto &writer : writers) {
        writer.second(*settings);
        rows.append(writer.first);
    }
    dirty.clear();
    writers.clear();

    settings->sync();
    bool ok = settings->status() == QSettings::NoError;
    if (!ok)
        qWarning() << "SettingsBinder: failed to write" << settings->fileName();
    foreach (const QPointer<QWidget> &widget, rows)
        if (widget)
            settingsrow::flash(settingsrow::row_of(widget), "saved", ok ? "true" : "error", ok ? saved_ms : error_ms);
    if (ok && saved_callback) saved_callback();
}
