// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELCONFIG_H
#define PANELCONFIG_H

#include <QDir>
#include <QFileInfo>
#include <QList>
#include <QSet>
#include <QSettings>
#include <QString>

// QSettings("Forest", "Panel") keys and defaults, shared by the panel and its settings page.
namespace panelconfig {

constexpr char position[] = "position"; // "Top", "Bottom", "Left", "Right"; compare lowercased
constexpr char position_default[] = "Bottom";
constexpr char autohide[] = "autohide";
constexpr bool autohide_default = false;
constexpr char autohide_delay[] = "autohide_delay"; // ms
constexpr int autohide_delay_default = 1000;
constexpr char separator_name[] = "separator";

struct PluginEntry {
    QString name; // applet name ("clock", "windowlist", ...) or "separator"
    QString id;   // unique per-instance id (e.g. "clock-1")
};

inline bool isValidAppletName(const QString &name)
{
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String(".."))
        return false;
    return !name.contains(QLatin1Char('/')) && !name.contains(QLatin1Char('\\'))
        && !name.contains(QLatin1Char('\0'));
}

inline QString appletNameFromLibraryFile(const QString &fileName)
{
    if (!fileName.startsWith(QLatin1String("lib")) || !fileName.endsWith(QLatin1String(".so")))
        return QString();
    const QString name = fileName.mid(3, fileName.size() - 6);
    return isValidAppletName(name) ? name : QString();
}

inline QString appletNameFromLegacyPath(const QString &path)
{
    const QString trimmed = path.trimmed();
    if (trimmed.isEmpty())
        return QString();
    if (trimmed == QLatin1String("separator") || trimmed == QLatin1String("seperator"))
        return QLatin1String(separator_name);
    if (!trimmed.contains(QLatin1Char('/')) && !trimmed.endsWith(QLatin1String(".so")))
        return isValidAppletName(trimmed) ? trimmed : QString();

    const QString fileName = QFileInfo(trimmed).fileName();
    const QString fromLib = appletNameFromLibraryFile(fileName);
    if (!fromLib.isEmpty())
        return fromLib;
    const QString base = QFileInfo(fileName).completeBaseName();
    return isValidAppletName(base) ? base : QString();
}

inline QString defaultAppletDir()
{
    return QStringLiteral(FOREST_LIB_DIR "/panel");
}

inline QString appletLibraryPath(const QString &name, const QString &appletDir = defaultAppletDir())
{
    if (!isValidAppletName(name) || name == QLatin1String(separator_name))
        return QString();
    return QDir(appletDir).filePath(QStringLiteral("lib") + name + QStringLiteral(".so"));
}

inline QString makeInstanceId(const QString &name, const QSet<QString> &usedIds)
{
    const QString base = isValidAppletName(name) ? name : QStringLiteral("applet");
    for (int n = 1; ; ++n) {
        const QString candidate = base + QLatin1Char('-') + QString::number(n);
        if (!usedIds.contains(candidate))
            return candidate;
    }
}

inline Qt::Edge edgeFromPosition(const QString &pos)
{
    const QString lower = pos.trimmed().toLower();
    if (lower == QLatin1String("top"))
        return Qt::TopEdge;
    if (lower == QLatin1String("left"))
        return Qt::LeftEdge;
    if (lower == QLatin1String("right"))
        return Qt::RightEdge;
    return Qt::BottomEdge;
}

inline QList<PluginEntry> readPlugins(QSettings &settings)
{
    QList<PluginEntry> entries;
    QSet<QString> usedIds;
    const int count = settings.beginReadArray(QStringLiteral("plugins"));
    entries.reserve(count);
    for (int i = 0; i < count; ++i) {
        settings.setArrayIndex(i);
        const QString name = settings.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty())
            continue;
        QString id = settings.value(QStringLiteral("id")).toString().trimmed();
        if (id.isEmpty() || usedIds.contains(id))
            id = makeInstanceId(name, usedIds);
        usedIds.insert(id);
        entries.append({name, id});
    }
    settings.endArray();
    return entries;
}

inline void writePlugins(QSettings &settings, const QList<PluginEntry> &entries)
{
    settings.remove(QStringLiteral("plugins"));
    settings.beginWriteArray(QStringLiteral("plugins"), entries.size());
    QSet<QString> usedIds;
    for (int i = 0; i < entries.size(); ++i) {
        const PluginEntry &entry = entries.at(i);
        QString id = entry.id.trimmed();
        if (id.isEmpty() || usedIds.contains(id))
            id = makeInstanceId(entry.name, usedIds);
        usedIds.insert(id);
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("name"), entry.name);
        settings.setValue(QStringLiteral("id"), id);
    }
    settings.endArray();
}

} // namespace panelconfig

#endif // PANELCONFIG_H
