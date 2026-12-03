// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FORESTBUS_H
#define FORESTBUS_H

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QLatin1String>
#include <QString>
#include <QVariantList>

// Single source of truth for Forest's session D-Bus endpoints and async calls.
namespace forestbus {

inline constexpr char service[] = "org.forest";

struct Endpoint {
    const char *service;
    const char *path;
    const char *interface;
};

// Objects under org.forest (owned by the `forest` shell process).
inline constexpr Endpoint shell           {service, "/org/forest",                   "org.forest"};
inline constexpr Endpoint desktop         {service, "/org/forest/desktop",           "org.forest.desktop"};
inline constexpr Endpoint panel           {service, "/org/forest/panel",             "org.forest.panel"};
inline constexpr Endpoint mainmenu        {service, "/org/forest/panel/mainmenu",    "org.forest.panel.mainmenu"};
inline constexpr Endpoint quicklaunch     {service, "/org/forest/panel/quicklaunch", "org.forest.panel.quicklaunch"};
inline constexpr Endpoint panel_clipboard {service, "/org/forest/panel/clipboard",   "org.forest.panel.clipboard"};
inline constexpr Endpoint hotkeys         {service, "/org/forest/hotkeys",           "org.forest.hotkeys"};
inline constexpr Endpoint showdesktop     {service, "/org/forest/showdesktop",       "org.forest.showdesktop"};
inline constexpr Endpoint displays        {service, "/org/forest/displays",          "org.forest.displays"};
inline constexpr Endpoint brightness      {service, "/org/forest/brightness",        "org.forest.brightness"};
inline constexpr Endpoint nightlight      {service, "/org/forest/nightlight",        "org.forest.nightlight"};
inline constexpr Endpoint mounts          {service, "/org/forest/mounts",            "org.forest.mounts"};
inline constexpr Endpoint volume          {service, "/org/forest/volume",            "org.forest.volume"};
inline constexpr Endpoint clipboard       {service, "/org/forest/clipboard",         "org.forest.clipboard"};

// Standalone Forest D-Bus services.
inline constexpr Endpoint settings      {"org.forest.Settings",     "/org/forest/Settings",     "org.forest.Settings"};
inline constexpr Endpoint display_power {"org.forest.DisplayPower", "/org/forest/DisplayPower", "org.forest.DisplayPower"};

inline QDBusMessage methodCall(const Endpoint &ep, const QString &method, const QVariantList &args = {}) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(ep.service), QLatin1String(ep.path), QLatin1String(ep.interface), method);
    if (!args.isEmpty())
        msg.setArguments(args);
    return msg;
}

// Asynchronous call without QDBusInterface (avoids synchronous Introspect).
inline QDBusPendingCall callAsync(const Endpoint &ep, const QString &method, const QVariantList &args = {}) {
    return QDBusConnection::sessionBus().asyncCall(methodCall(ep, method, args));
}

inline bool connectSignal(const Endpoint &ep, const QString &signal, QObject *receiver, const char *slot) {
    return QDBusConnection::sessionBus().connect(
        QLatin1String(ep.service), QLatin1String(ep.path), QLatin1String(ep.interface),
        signal, receiver, slot);
}

} // namespace forestbus

#endif // FORESTBUS_H
