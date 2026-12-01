// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef BRIGHTNESSCONFIG_H
#define BRIGHTNESSCONFIG_H

// D-Bus constants and bounds shared by BrightnessService and DisplaysPage.
namespace brightnessconfig {

inline constexpr char dbus_service[] = "org.forest";
inline constexpr char dbus_path[] = "/org/forest/brightness";
inline constexpr char dbus_interface[] = "org.forest.brightness";

inline constexpr int step_percent = 5;
inline constexpr int min_percent = 1;
inline constexpr int max_percent = 100;

} // namespace brightnessconfig

#endif // BRIGHTNESSCONFIG_H
