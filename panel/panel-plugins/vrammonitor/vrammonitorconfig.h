// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef VRAMMONITORCONFIG_H
#define VRAMMONITORCONFIG_H

#include <QColor>

// QSettings("Forest", "VRAM Monitor") keys and defaults, shared by the applet and its settings page.
namespace vrammonitorconfig {

constexpr char settings_app[] = "VRAM Monitor";
constexpr char path[] = "desktop/panel/vrammonitor"; // must match vrammonitor.json's "settings"
constexpr char device[] = "device";                  // empty = auto (primary GPU)
constexpr char vramcolor[] = "vramcolor";
inline const QColor vramcolor_default = QColor(180, 90, 255);
constexpr char gttcolor[] = "gttcolor";
inline const QColor gttcolor_default = QColor(95, 45, 145);

}

#endif // VRAMMONITORCONFIG_H
