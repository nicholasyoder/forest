// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef BRIGHTNESSCONFIG_H
#define BRIGHTNESSCONFIG_H

// Bounds shared by BrightnessService and DisplaysPage.
namespace brightnessconfig {

inline constexpr int step_percent = 5;
inline constexpr int min_percent = 1;
inline constexpr int max_percent = 100;

} // namespace brightnessconfig

#endif // BRIGHTNESSCONFIG_H
