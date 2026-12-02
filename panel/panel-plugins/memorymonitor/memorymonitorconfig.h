// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MEMORYMONITORCONFIG_H
#define MEMORYMONITORCONFIG_H

#include <QColor>

// QSettings("Forest", "Memory Monitor") keys and defaults, shared by the applet and its settings page.
namespace memorymonitorconfig {

constexpr char settings_app[] = "Memory Monitor";
constexpr char path[] = "desktop/panel/memorymonitor"; // must match memorymonitor.json's "settings"
constexpr char ramcolor[] = "RAMcolor";
constexpr char ramopacity[] = "RAMopacity"; // legacy; removed once saved as #AARRGGBB
inline const QColor ramcolor_default = Qt::red;
constexpr char swapcolor[] = "Swapcolor";
constexpr char swapopacity[] = "Swapopacity"; // legacy; removed once saved as #AARRGGBB
inline const QColor swapcolor_default = QColor(100, 0, 0);
constexpr char swapbehavior[] = "swapbehavior";
constexpr char swap_disabled[] = "disabled";
constexpr char swap_combine[] = "combine";
constexpr char swap_separate[] = "showseperate";

}

#endif // MEMORYMONITORCONFIG_H
