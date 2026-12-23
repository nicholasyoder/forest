// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GPUMONITORCONFIG_H
#define GPUMONITORCONFIG_H

#include <QColor>

// Keys and defaults of an instance's settings (panelconfig::instanceSettings()), shared by the applet
// and its settings page.
namespace gpumonitorconfig {

constexpr char device[] = "device";                 // empty = auto (primary GPU)
constexpr char foregroundcolor[] = "foregroundcolor";
inline const QColor foregroundcolor_default = QColor(0, 180, 255);

}

#endif // GPUMONITORCONFIG_H
