// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef VOLUMECONFIG_H
#define VOLUMECONFIG_H

// QSettings("Forest", "Volume Manager") keys, defaults, and D-Bus constants
// shared by VolumeService, the volume panel applet, and its settings page.
namespace volumeconfig {

inline constexpr char path[] = "desktop/panel/volume"; // must match volume.json's "settings"
inline constexpr char settings_app[] = "Volume Manager";

inline constexpr char dbus_service[] = "org.forest";
inline constexpr char dbus_path[] = "/org/forest/volume";
inline constexpr char dbus_interface[] = "org.forest.volume";

inline constexpr char step[] = "step";
inline constexpr int step_default = 5;
inline constexpr int step_min = 1;
inline constexpr int step_max = 20;

inline constexpr char allow_overdrive[] = "allow_overdrive";
inline constexpr bool allow_overdrive_default = false;
inline constexpr int normal_max_volume = 100;
inline constexpr int overdrive_max_volume = 150;

inline constexpr char show_inputs[] = "show_inputs";
inline constexpr bool show_inputs_default = true;

// PulseAudio sink/source names hidden from the panel popup (the active default is always shown).
inline constexpr char hidden_sinks[] = "hidden_sinks";
inline constexpr char hidden_sources[] = "hidden_sources";

} // namespace volumeconfig

#endif // VOLUMECONFIG_H
