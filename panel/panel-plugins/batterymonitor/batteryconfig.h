// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef BATTERYCONFIG_H
#define BATTERYCONFIG_H

namespace batteryconfig {

inline constexpr const char *path = "desktop/panel/batterymonitor";

inline constexpr const char *show_peripherals = "batterymonitor/show_peripherals";
inline constexpr bool show_peripherals_default = false;

inline constexpr const char *low_notify_enabled = "batterymonitor/low_notify_enabled";
inline constexpr bool low_notify_enabled_default = true;

inline constexpr const char *low_threshold = "batterymonitor/low_threshold";
inline constexpr int low_threshold_default = 15;

inline constexpr const char *critical_threshold = "batterymonitor/critical_threshold";
inline constexpr int critical_threshold_default = 5;

inline constexpr const char *critical_action = "batterymonitor/critical_action";
inline constexpr const char *critical_action_default = "notify";

inline constexpr const char *action_notify = "notify";
inline constexpr const char *action_suspend = "suspend";
inline constexpr const char *action_hibernate = "hibernate";

} // namespace batteryconfig

#endif // BATTERYCONFIG_H
