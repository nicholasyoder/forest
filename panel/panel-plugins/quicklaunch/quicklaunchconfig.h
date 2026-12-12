// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FOREST_QUICKLAUNCHCONFIG_H
#define FOREST_QUICKLAUNCHCONFIG_H

#include <QSettings>
#include <QString>
#include <QStringList>

namespace quicklaunchconfig {

inline QStringList readLaunchers(QSettings &settings)
{
    QStringList paths;
    const int count = settings.beginReadArray(QStringLiteral("launchers"));
    paths.reserve(count);
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        paths.append(settings.value(QStringLiteral("path")).toString());
    }
    settings.endArray();
    return paths;
}

inline void writeLaunchers(QSettings &settings, const QStringList &paths)
{
    settings.remove(QStringLiteral("launchers"));
    settings.beginWriteArray(QStringLiteral("launchers"), paths.size());
    for (int i = 0; i < paths.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("path"), paths.at(i));
    }
    settings.endArray();
}

} // namespace quicklaunchconfig

#endif // FOREST_QUICKLAUNCHCONFIG_H
