// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CLOCKCONFIG_H
#define CLOCKCONFIG_H

// Keys and defaults of an instance's settings (panelconfig::instanceSettings()), shared by the applet
// and its settings page.
namespace clockconfig {

constexpr char twelvehour[] = "12hour";
constexpr bool twelvehour_default = true;
constexpr char showseconds[] = "showseconds";
constexpr bool showseconds_default = false;

}

#endif // CLOCKCONFIG_H
