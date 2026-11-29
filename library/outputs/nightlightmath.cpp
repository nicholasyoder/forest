// SPDX-License-Identifier: LGPL-3.0-or-later

#include "nightlightmath.h"

#include <algorithm>
#include <cmath>

namespace nightlightmath {

namespace {

constexpr int kSecondsPerDay = 86400;

struct LinearRgb {
    double r, g, b;
};

// Kang et al. (2002) Planckian locus chromaticity -> linear sRGB.
LinearRgb planckianLinearRgb(double kelvin) {
    const double t = kelvin;
    const double t2 = t * t;
    const double t3 = t2 * t;

    double x = 0.0;
    if (t <= 4000.0)
        x = -0.2661239e9 / t3 - 0.2343589e6 / t2 + 0.8776956e3 / t + 0.179910;
    else
        x = -3.0258469e9 / t3 + 2.1070379e6 / t2 + 0.2226347e3 / t + 0.240390;

    const double x2 = x * x;
    const double x3 = x2 * x;
    double y = 0.0;
    if (t <= 2222.0)
        y = -1.1063814 * x3 - 1.34811020 * x2 + 2.18555832 * x - 0.20219683;
    else if (t <= 4000.0)
        y = -0.9549476 * x3 - 1.37418593 * x2 + 2.09137015 * x - 0.16748867;
    else
        y = 3.0817580 * x3 - 5.87338670 * x2 + 3.75112997 * x - 0.37001483;

    const double X = x / y;
    const double Y = 1.0;
    const double Z = (1.0 - x - y) / y;

    return {
        3.2404542 * X - 1.5371385 * Y - 0.4985314 * Z,
        -0.9692660 * X + 1.8760108 * Y + 0.0415560 * Z,
        0.0556434 * X - 0.2040259 * Y + 1.0572252 * Z,
    };
}

double srgbEncode(double c) {
    if (c <= 0.0031308)
        return 12.92 * c;
    return 1.055 * std::pow(c, 1.0 / 2.4) - 0.055;
}

} // namespace

Rgb temperatureToRgb(int kelvin) {
    const int clamped = std::clamp(kelvin, nightlightconfig::min_temp, nightlightconfig::max_temp);
    if (clamped >= nightlightconfig::max_temp)
        return {1.0, 1.0, 1.0};

    // Normalize relative to 6500 K so max_temp maps seamlessly to identity (1, 1, 1).
    static const LinearRgb ref = planckianLinearRgb(nightlightconfig::max_temp);
    const LinearRgb raw = planckianLinearRgb(clamped);

    double r = std::max(0.0, raw.r / ref.r);
    double g = std::max(0.0, raw.g / ref.g);
    double b = std::max(0.0, raw.b / ref.b);
    const double peak = std::max({r, g, b});
    if (peak > 0.0) {
        r /= peak;
        g /= peak;
        b /= peak;
    }

    return {
        std::clamp(srgbEncode(r), 0.0, 1.0),
        std::clamp(srgbEncode(g), 0.0, 1.0),
        std::clamp(srgbEncode(b), 0.0, 1.0),
    };
}

void fillGammaTable(uint16_t *table, uint32_t rampSize, int kelvin) {
    if (!table || rampSize == 0)
        return;
    const Rgb rgb = temperatureToRgb(kelvin);
    uint16_t *r = table;
    uint16_t *g = table + rampSize;
    uint16_t *b = table + 2 * rampSize;
    const double denom = rampSize > 1 ? double(rampSize - 1) : 1.0;

    for (uint32_t i = 0; i < rampSize; ++i) {
        const double v = double(i) / denom;
        r[i] = static_cast<uint16_t>(std::lround(std::clamp(v * rgb.r, 0.0, 1.0) * 65535.0));
        g[i] = static_cast<uint16_t>(std::lround(std::clamp(v * rgb.g, 0.0, 1.0) * 65535.0));
        b[i] = static_cast<uint16_t>(std::lround(std::clamp(v * rgb.b, 0.0, 1.0) * 65535.0));
    }
}

ScheduleState evaluateSchedule(const NightLightConfig &cfg, const QTime &now) {
    if (!cfg.enabled)
        return {Phase::Off, nightlightconfig::max_temp, QTime(), 0};

    if (cfg.mode == QLatin1String(nightlightconfig::mode_always))
        return {Phase::AlwaysOn, cfg.nightTemp, QTime(), 0};

    const int t = QTime(0, 0).secsTo(now);
    const int start = QTime(0, 0).secsTo(cfg.startTime);
    const int end = QTime(0, 0).secsTo(cfg.endTime);
    const int nightLen = (end - start + kSecondsPerDay) % kSecondsPerDay;
    if (nightLen == 0)
        return {Phase::Day, cfg.dayTemp, QTime(), 0};

    const int dayLen = kSecondsPerDay - nightLen;
    const int dur = std::clamp(cfg.transitionMinutes, 0, nightlightconfig::max_transition_minutes) * 60;
    const int eveningDur = std::min(dur, nightLen);
    const int morningDur = std::min(dur, dayLen);
    const int sinceStart = (t - start + kSecondsPerDay) % kSecondsPerDay;

    if (sinceStart < nightLen) {
        if (eveningDur > 0 && sinceStart < eveningDur) {
            const double frac = double(sinceStart) / double(eveningDur);
            const int temp = static_cast<int>(std::lround(cfg.dayTemp + (cfg.nightTemp - cfg.dayTemp) * frac));
            return {Phase::TransitionToNight, temp, cfg.startTime.addSecs(eveningDur), eveningDur - sinceStart};
        }
        return {Phase::Night, cfg.nightTemp, cfg.endTime, nightLen - sinceStart};
    }

    const int sinceEnd = sinceStart - nightLen;
    if (morningDur > 0 && sinceEnd < morningDur) {
        const double frac = double(sinceEnd) / double(morningDur);
        const int temp = static_cast<int>(std::lround(cfg.nightTemp + (cfg.dayTemp - cfg.nightTemp) * frac));
        return {Phase::TransitionToDay, temp, cfg.endTime.addSecs(morningDur), morningDur - sinceEnd};
    }
    return {Phase::Day, cfg.dayTemp, cfg.startTime, dayLen - sinceEnd};
}

} // namespace nightlightmath
