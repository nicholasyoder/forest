// SPDX-License-Identifier: LGPL-3.0-or-later

#include "pluginutills.h"

#include <QSettings>

pluginutills::pluginutills() = default;

QStringList pluginutills::get_plugin_paths(){
    QStringList paths;
    const QString plugin_base_path = QString(FOREST_LIB_DIR) + "/";
    QSettings settings("Forest", "Forest");
    const int count = settings.beginReadArray(QStringLiteral("plugins"));
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        if (!settings.value(QStringLiteral("enabled"), false).toBool())
            continue;
        const QString plugin_name = settings.value(QStringLiteral("name")).toString();
        paths.append(plugin_base_path + "lib" + plugin_name + "-app.so");
    }
    settings.endArray();
    return paths;
}
