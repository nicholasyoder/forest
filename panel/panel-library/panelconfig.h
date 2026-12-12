// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELCONFIG_H
#define PANELCONFIG_H

#include <QList>
#include <QSettings>
#include <QString>

// QSettings("Forest", "Panel") keys and defaults, shared by the panel and its settings page.
namespace panelconfig {

constexpr char position[] = "position"; // "Top" or "Bottom"; compare lowercased
constexpr char position_default[] = "Bottom";
constexpr char autohide[] = "autohide";
constexpr bool autohide_default = false;
constexpr char autohide_delay[] = "autohide_delay"; // ms
constexpr int autohide_delay_default = 1000;

struct PluginEntry {
    QString path;
    bool enabled = false;
};

inline QList<PluginEntry> readPlugins(QSettings &settings)
{
    QList<PluginEntry> entries;
    const int count = settings.beginReadArray(QStringLiteral("plugins"));
    entries.reserve(count);
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        entries.append({
            settings.value(QStringLiteral("path")).toString(),
            settings.value(QStringLiteral("enabled"), false).toBool(),
        });
    }
    settings.endArray();
    return entries;
}

inline void writePlugins(QSettings &settings, const QList<PluginEntry> &entries)
{
    settings.remove(QStringLiteral("plugins"));
    settings.beginWriteArray(QStringLiteral("plugins"), entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("path"), entries.at(i).path);
        settings.setValue(QStringLiteral("enabled"), entries.at(i).enabled);
    }
    settings.endArray();
}

}

#endif // PANELCONFIG_H
