// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CPUMONITORCONFIG_H
#define CPUMONITORCONFIG_H

#include <QColor>

// Keys and defaults of an instance's settings (panelconfig::instanceSettings()), shared by the applet
// and its settings page.
namespace cpumonitorconfig {

constexpr char foregroundcolor[] = "foregroundcolor";
constexpr char foregroundopacity[] = "foregroundopacity"; // legacy; removed once saved as #AARRGGBB
inline const QColor foregroundcolor_default = Qt::green;

}

#endif // CPUMONITORCONFIG_H
