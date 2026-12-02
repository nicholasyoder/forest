// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CPUMONITORCONFIG_H
#define CPUMONITORCONFIG_H

#include <QColor>

// QSettings("Forest", "CPU Monitor") keys and defaults, shared by the applet and its settings page.
namespace cpumonitorconfig {

constexpr char settings_app[] = "CPU Monitor";
constexpr char path[] = "desktop/panel/cpumonitor"; // must match cpumonitor.json's "settings"
constexpr char foregroundcolor[] = "foregroundcolor";
constexpr char foregroundopacity[] = "foregroundopacity"; // legacy; removed once saved as #AARRGGBB
inline const QColor foregroundcolor_default = Qt::green;

}

#endif // CPUMONITORCONFIG_H
