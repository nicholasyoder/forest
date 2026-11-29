// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef NIGHTLIGHTCONFIG_H
#define NIGHTLIGHTCONFIG_H

#include <QSettings>
#include <QString>
#include <QTime>

#include <algorithm>

// QSettings("Forest", "Forest") [night_light] keys and defaults, shared by the service and settings page.
namespace nightlightconfig {

constexpr char group[] = "night_light";

constexpr char enabled[] = "enabled";
constexpr bool enabled_default = false;

constexpr char mode[] = "mode"; // "schedule" or "always"
constexpr char mode_schedule[] = "schedule";
constexpr char mode_always[] = "always";
constexpr char mode_default[] = "schedule";

constexpr char day_temp[] = "day_temp"; // Kelvin
constexpr int day_temp_default = 6500;
constexpr char night_temp[] = "night_temp"; // Kelvin
constexpr int night_temp_default = 4000;

constexpr int min_temp = 1700;
constexpr int max_temp = 6500;
constexpr int temp_step = 100;

constexpr char start_time[] = "start_time"; // HH:mm
constexpr char start_time_default[] = "21:00";
constexpr char end_time[] = "end_time"; // HH:mm
constexpr char end_time_default[] = "07:00";

constexpr char transition_minutes[] = "transition_minutes";
constexpr int transition_minutes_default = 30;
constexpr int max_transition_minutes = 120;

constexpr char dbus_service[] = "org.forest";
constexpr char dbus_path[] = "/org/forest/nightlight";
constexpr char dbus_interface[] = "org.forest.nightlight";

} // namespace nightlightconfig

struct NightLightConfig {
    bool enabled = nightlightconfig::enabled_default;
    QString mode = QString::fromLatin1(nightlightconfig::mode_default);
    int dayTemp = nightlightconfig::day_temp_default;
    int nightTemp = nightlightconfig::night_temp_default;
    QTime startTime = QTime(21, 0);
    QTime endTime = QTime(7, 0);
    int transitionMinutes = nightlightconfig::transition_minutes_default;

    static NightLightConfig load() {
        QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
        settings.beginGroup(QLatin1String(nightlightconfig::group));

        NightLightConfig cfg;
        cfg.enabled = settings.value(QLatin1String(nightlightconfig::enabled), cfg.enabled).toBool();

        const QString mode = settings.value(QLatin1String(nightlightconfig::mode), cfg.mode).toString();
        if (mode == QLatin1String(nightlightconfig::mode_always))
            cfg.mode = QLatin1String(nightlightconfig::mode_always);
        else
            cfg.mode = QLatin1String(nightlightconfig::mode_schedule);

        cfg.dayTemp = std::clamp(
            settings.value(QLatin1String(nightlightconfig::day_temp), cfg.dayTemp).toInt(),
            nightlightconfig::min_temp, nightlightconfig::max_temp);
        cfg.nightTemp = std::clamp(
            settings.value(QLatin1String(nightlightconfig::night_temp), cfg.nightTemp).toInt(),
            nightlightconfig::min_temp, nightlightconfig::max_temp);

        const QTime start = QTime::fromString(
            settings.value(QLatin1String(nightlightconfig::start_time), QLatin1String(nightlightconfig::start_time_default)).toString(),
            QStringLiteral("HH:mm"));
        if (start.isValid()) cfg.startTime = start;

        const QTime end = QTime::fromString(
            settings.value(QLatin1String(nightlightconfig::end_time), QLatin1String(nightlightconfig::end_time_default)).toString(),
            QStringLiteral("HH:mm"));
        if (end.isValid()) cfg.endTime = end;

        cfg.transitionMinutes = std::clamp(
            settings.value(QLatin1String(nightlightconfig::transition_minutes), cfg.transitionMinutes).toInt(),
            0, nightlightconfig::max_transition_minutes);

        return cfg;
    }
};

#endif // NIGHTLIGHTCONFIG_H
