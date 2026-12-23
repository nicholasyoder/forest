// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAPHMONITORCONFIG_H
#define GRAPHMONITORCONFIG_H

#include <QColor>

// Common QSettings keys and defaults shared by GraphMonitor applets and their settings pages.
namespace graphmonitorconfig {

constexpr char backgroundcolor[] = "backgroundcolor";
constexpr char backgroundopacity[] = "backgroundopacity"; // legacy; removed once saved as #AARRGGBB
inline const QColor backgroundcolor_default = Qt::black;
constexpr char updateinterval[] = "updateinterval";
constexpr int updateinterval_default = 500;
constexpr char command[] = "command";
constexpr char width[] = "width"; // along the panel
constexpr int width_default = 40;

}

#endif // GRAPHMONITORCONFIG_H
