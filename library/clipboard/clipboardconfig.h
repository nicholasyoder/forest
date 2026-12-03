// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CLIPBOARDCONFIG_H
#define CLIPBOARDCONFIG_H

// QSettings("Forest", "Clipboard") keys, defaults, and D-Bus constants shared by
// ClipboardService, the clipboard panel applet, and its settings page.
namespace clipboardconfig {

inline constexpr char service_settings_path[] = "desktop/clipboard";
inline constexpr char applet_settings_path[] = "desktop/panel/clipboard"; // must match clipboard.json's "settings"
inline constexpr char settings_app[] = "Clipboard";

inline constexpr char dbus_service[] = "org.forest";
inline constexpr char dbus_path[] = "/org/forest/clipboard";
inline constexpr char dbus_interface[] = "org.forest.clipboard";

inline constexpr char panel_dbus_path[] = "/org/forest/panel/clipboard";
inline constexpr char panel_dbus_interface[] = "org.forest.panel.clipboard";

inline constexpr char max_items[] = "max_items";
inline constexpr int max_items_default = 50;
inline constexpr int max_items_min = 5;
inline constexpr int max_items_max = 500;

inline constexpr char persist_on_exit[] = "persist_on_exit";
inline constexpr bool persist_on_exit_default = true;

inline constexpr char save_history[] = "save_history";
inline constexpr bool save_history_default = true;

inline constexpr char store_images[] = "store_images";
inline constexpr bool store_images_default = true;

inline constexpr char max_item_size_mb[] = "max_item_size_mb";
inline constexpr int max_item_size_mb_default = 10;
inline constexpr int max_item_size_mb_min = 1;
inline constexpr int max_item_size_mb_max = 50;

inline constexpr char ignore_whitespace[] = "ignore_whitespace";
inline constexpr bool ignore_whitespace_default = true;

inline constexpr char hide_when_empty[] = "hide_when_empty";
inline constexpr bool hide_when_empty_default = false;

} // namespace clipboardconfig

#endif // CLIPBOARDCONFIG_H
