// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FOREST_SESSIONCONFIG_H
#define FOREST_SESSIONCONFIG_H

#include <QSettings>
#include <QString>
#include <QStringList>

// QSettings("Forest", "Session") keys and Autostart array codec,
// shared by forest-session and session-settings.
namespace sessionconfig {

inline constexpr char kLaunchXdgAutostart[] = "launch_xdg_autostart";
inline constexpr bool kLaunchXdgAutostartDefault = true;

inline QStringList readAutostartCommands(QSettings &settings)
{
    QStringList commands;
    const int count = settings.beginReadArray(QStringLiteral("Autostart"));
    commands.reserve(count);
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        commands.append(settings.value(QStringLiteral("command")).toString());
    }
    settings.endArray();
    return commands;
}

inline void writeAutostartCommands(QSettings &settings, const QStringList &commands)
{
    settings.remove(QStringLiteral("Autostart"));
    settings.beginWriteArray(QStringLiteral("Autostart"), commands.size());
    for (int i = 0; i < commands.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("command"), commands.at(i));
    }
    settings.endArray();
}

} // namespace sessionconfig

#endif // FOREST_SESSIONCONFIG_H
