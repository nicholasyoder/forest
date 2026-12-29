// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELCONFIG_H
#define PANELCONFIG_H

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QSet>
#include <QSettings>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <optional>

// QSettings("Forest", "Panel") keys, defaults and codec, shared by the panel and Forest Settings:
// a `panels` list of IDs, and a group per panel with its settings and `applets` array.
namespace panelconfig {

constexpr char panels[] = "panels";
constexpr char default_panel_id[] = "panel-1";

// Keys in a panel's group.
constexpr char applets[] = "applets";
constexpr char position[] = "position"; // "Top", "Bottom", "Left", "Right"; compare lowercased
constexpr char position_default[] = "Bottom";
constexpr char autohide[] = "autohide";
constexpr bool autohide_default = false;
constexpr char autohide_delay[] = "autohide_delay"; // ms
constexpr int autohide_delay_default = 1000;
constexpr char length[] = "length";
constexpr char length_full[] = "full";
constexpr char length_contents[] = "contents"; // as long as its applets
constexpr const char *length_default = length_full;
// Of the applets in a full panel without a stretcher, or of the whole panel if it fits its contents.
constexpr char alignment[] = "alignment";
constexpr char alignment_start[] = "start"; // left or top
constexpr char alignment_center[] = "center";
constexpr char alignment_end[] = "end";     // right or bottom
constexpr const char *alignment_default = alignment_center;
constexpr char size[] = "size";           // percent (min_size..max_size); absent = global UI size
constexpr char text_size[] = "text_size"; // percent (min_size..max_size); absent = automatic
constexpr int min_size = 75;
constexpr int max_size = 250;
constexpr int default_size = 100;

// Keys in Forest.conf.
constexpr char global_ui_size[] = "ui_size";
constexpr char global_ui_text_size[] = "ui_text_size";

struct PanelScale {
    int uiPercent = default_size;
    int textPercent = default_size;
    bool matchesGlobal = true;

    qreal uiScale() const { return uiPercent / 100.0; }
    qreal textScale() const { return textPercent / 100.0; }
};

inline std::optional<int> readSize(const QSettings &settings, const char *key)
{
    if (!settings.contains(QLatin1String(key)))
        return std::nullopt;
    bool ok = false;
    const int value = settings.value(QLatin1String(key)).toInt(&ok);
    if (!ok || value <= 0)
        return std::nullopt;
    return std::clamp(value, min_size, max_size);
}

inline PanelScale readGlobalScale(const QSettings &forestSettings)
{
    const int ui = readSize(forestSettings, global_ui_size).value_or(default_size);
    const int text = readSize(forestSettings, global_ui_text_size).value_or(ui);
    return {ui, text, true};
}

inline PanelScale resolveScale(std::optional<int> panelSize, std::optional<int> panelTextSize,
                               const PanelScale &global)
{
    const int ui = panelSize.value_or(global.uiPercent);
    const int text = panelTextSize.value_or(panelSize.value_or(global.textPercent));
    return {ui, text, ui == global.uiPercent && text == global.textPercent};
}

inline PanelScale resolveScale(const QSettings &panelSettings, const QSettings &forestSettings)
{
    return resolveScale(readSize(panelSettings, size), readSize(panelSettings, text_size),
                        readGlobalScale(forestSettings));
}

inline int scalePx(int px, qreal scale)
{
    if (px <= 0)
        return px;
    return qMax(1, int(std::lround(px * scale)));
}

// Items built into the panel, any number of each.
constexpr char separator_name[] = "separator";
constexpr char stretcher_name[] = "stretcher"; // takes the free space

struct PluginEntry {
    QString name; // applet name ("clock", "taskbar", ...) or a built-in item's
    QString id;   // unique across all panels, never changes (e.g. "clock-1")
};

struct PanelEntry {
    QString id;
    QList<PluginEntry> applets;
    // Where it's shown: its position, a free edge if another panel has that one, or nowhere.
    std::optional<Qt::Edge> edge = std::nullopt;
};

inline bool isBuiltIn(const QString &name)
{
    return name == QLatin1String(separator_name) || name == QLatin1String(stretcher_name);
}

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
    if (!isValidAppletName(name) || isBuiltIn(name))
        return QString();
    return QDir(appletDir).filePath(QStringLiteral("lib") + name + QStringLiteral(".so"));
}

// QSettings application name of an instance's own settings, ~/.config/Forest/panel/<id>.conf.
inline QString instanceSettings(const QString &id)
{
    return QStringLiteral("panel/") + id;
}

inline QString instanceFile(const QString &id)
{
    return QSettings(QStringLiteral("Forest"), instanceSettings(id)).fileName();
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

// For a new applet: also skips IDs with a leftover file, whose settings it would inherit.
inline QString makeNewInstanceId(const QString &name, QSet<QString> usedIds)
{
    for (;;) {
        const QString id = makeInstanceId(name, usedIds);
        if (!QFile::exists(instanceFile(id)))
            return id;
        usedIds.insert(id);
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

inline QString positionFromEdge(Qt::Edge edge)
{
    switch (edge) {
    case Qt::TopEdge:   return QStringLiteral("Top");
    case Qt::LeftEdge:  return QStringLiteral("Left");
    case Qt::RightEdge: return QStringLiteral("Right");
    default:            return QStringLiteral("Bottom");
    }
}

// The edges a panel can be put on; new ones take the first free one.
constexpr Qt::Edge edges[] = {Qt::TopEdge, Qt::BottomEdge, Qt::LeftEdge, Qt::RightEdge};

inline std::optional<Qt::Edge> freeEdge(const QList<PanelEntry> &list)
{
    for (Qt::Edge edge : edges) {
        if (std::none_of(list.cbegin(), list.cend(), [edge](const PanelEntry &panel) { return panel.edge == edge; }))
            return edge;
    }
    return std::nullopt;
}

// Never empty: without a usable `panels` list there's a single default panel.
// Missing, invalid and duplicate applet IDs are replaced, the same way on every read.
inline QList<PanelEntry> readPanels(QSettings &settings)
{
    QList<PanelEntry> list;
    QSet<QString> seenPanels;
    QStringList ids = settings.value(QLatin1String(panels)).toStringList();
    ids.removeIf([&seenPanels](const QString &id) {
        if (!isValidAppletName(id) || seenPanels.contains(id))
            return true;
        seenPanels.insert(id);
        return false;
    });
    if (ids.isEmpty())
        ids.append(QLatin1String(default_panel_id));
    for (const QString &id : std::as_const(ids)) {
        PanelEntry panel{id, {}};
        settings.beginGroup(id);
        const Qt::Edge edge = edgeFromPosition(
            settings.value(QLatin1String(position), QLatin1String(position_default)).toString());
        if (std::none_of(list.cbegin(), list.cend(), [edge](const PanelEntry &other) { return other.edge == edge; }))
            panel.edge = edge;
        const int count = settings.beginReadArray(QLatin1String(applets));
        for (int i = 0; i < count; ++i) {
            settings.setArrayIndex(i);
            const QString name = settings.value(QStringLiteral("name")).toString().trimmed();
            if (!name.isEmpty())
                panel.applets.append({name, settings.value(QStringLiteral("id")).toString().trimmed()});
        }
        settings.endArray();
        settings.endGroup();
        list.append(panel);
    }
    for (PanelEntry &panel : list) {
        if (!panel.edge)
            panel.edge = freeEdge(list);
    }

    QSet<QString> usedIds;
    QList<PluginEntry *> needId;
    for (PanelEntry &panel : list) {
        for (PluginEntry &entry : panel.applets) {
            if (isValidAppletName(entry.id) && !usedIds.contains(entry.id))
                usedIds.insert(entry.id);
            else
                needId.append(&entry);
        }
    }
    for (PluginEntry *entry : std::as_const(needId)) {
        entry->id = makeInstanceId(entry->name, usedIds);
        usedIds.insert(entry->id);
    }
    return list;
}

inline QList<PluginEntry> allApplets(const QList<PanelEntry> &list)
{
    QList<PluginEntry> entries;
    for (const PanelEntry &panel : list)
        entries += panel.applets;
    return entries;
}

inline void writeApplets(QSettings &settings, const QString &panelId, const QList<PluginEntry> &entries)
{
    QStringList ids = settings.value(QLatin1String(panels)).toStringList();
    if (!ids.contains(panelId)) {
        ids.append(panelId);
        settings.setValue(QLatin1String(panels), ids);
    }
    settings.beginGroup(panelId);
    settings.remove(QLatin1String(applets));
    settings.beginWriteArray(QLatin1String(applets), entries.size());
    for (int i = 0; i < entries.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("name"), entries.at(i).name);
        settings.setValue(QStringLiteral("id"), entries.at(i).id);
    }
    settings.endArray();
    settings.endGroup();
}

inline void writePanelIds(QSettings &settings, const QStringList &ids)
{
    settings.setValue(QLatin1String(panels), ids);
}

inline void writePanelIds(QSettings &settings, const QList<PanelEntry> &list)
{
    QStringList ids;
    ids.reserve(list.size());
    for (const PanelEntry &panel : list)
        ids.append(panel.id);
    writePanelIds(settings, ids);
}

inline void writePosition(QSettings &settings, const QString &panelId, Qt::Edge edge)
{
    settings.setValue(panelId + QLatin1Char('/') + QLatin1String(position), positionFromEdge(edge));
}

// Swaps with the panel that is already there, if any.
inline void moveToEdge(QSettings &settings, const QString &panelId, Qt::Edge edge)
{
    const QList<PanelEntry> list = readPanels(settings);
    const auto panel = std::find_if(list.cbegin(), list.cend(), [&](const PanelEntry &p) { return p.id == panelId; });
    const auto other = std::find_if(list.cbegin(), list.cend(), [&](const PanelEntry &p) { return p.edge == edge; });
    if (panel == list.cend() || panel == other || (other != list.cend() && !panel->edge))
        return;
    writePosition(settings, panelId, edge);
    if (other != list.cend())
        writePosition(settings, other->id, *panel->edge);
}

// Adds an empty panel on a free edge. Returns its ID, or an empty string if there is no such edge.
inline QString addPanel(QSettings &settings)
{
    QList<PanelEntry> list = readPanels(settings);
    const std::optional<Qt::Edge> edge = freeEdge(list);
    if (!edge)
        return QString();
    QSet<QString> usedIds;
    for (const PanelEntry &panel : std::as_const(list))
        usedIds.insert(panel.id);
    const QString id = makeInstanceId(QStringLiteral("panel"), usedIds);
    list.append({id, {}, edge});
    settings.remove(id); // leftovers of an earlier one
    writePanelIds(settings, list);
    writePosition(settings, id, *edge);
    writeApplets(settings, id, {});
    return id;
}

// Keeps the last one.
inline void removePanel(QSettings &settings, const QString &panelId)
{
    QList<PanelEntry> list = readPanels(settings);
    if (list.size() < 2)
        return;
    list.removeIf([&panelId](const PanelEntry &panel) { return panel.id == panelId; });
    writePanelIds(settings, list);
    settings.remove(panelId);
}

} // namespace panelconfig

#endif // PANELCONFIG_H
