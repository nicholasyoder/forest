// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GPUMONITORCONFIG_H
#define GPUMONITORCONFIG_H

#include <QColor>

// QSettings("Forest", "GPU Monitor") keys and defaults, shared by the applet and its settings page.
namespace gpumonitorconfig {

constexpr char settings_app[] = "GPU Monitor";
constexpr char path[] = "desktop/panel/gpumonitor"; // must match gpumonitor.json's "settings"
constexpr char device[] = "device";                 // empty = auto (primary GPU)
constexpr char foregroundcolor[] = "foregroundcolor";
inline const QColor foregroundcolor_default = QColor(0, 180, 255);

}

#endif // GPUMONITORCONFIG_H
