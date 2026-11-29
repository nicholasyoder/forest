// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef NIGHTLIGHTMATH_H
#define NIGHTLIGHTMATH_H

#include "nightlightconfig.h"

#include <QTime>

#include <cstdint>

namespace nightlightmath {

struct Rgb {
    double r = 1.0;
    double g = 1.0;
    double b = 1.0;
};

enum class Phase {
    Off,
    AlwaysOn,
    Day,
    TransitionToNight,
    Night,
    TransitionToDay,
};

struct ScheduleState {
    Phase phase = Phase::Off;
    int temperature = nightlightconfig::max_temp;
    QTime nextChange;
    int secondsUntilNextChange = 0;
};

Rgb temperatureToRgb(int kelvin);
void fillGammaTable(uint16_t *table, uint32_t rampSize, int kelvin);
ScheduleState evaluateSchedule(const NightLightConfig &cfg, const QTime &now);

} // namespace nightlightmath

#endif // NIGHTLIGHTMATH_H
