// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELPAGES_H
#define PANELPAGES_H

#include <QDir>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QString>

#include <algorithm>

#include "panelconfig.h"
#include "pluginloader.h"
#include "settings_plugin_interface.h"

// The settings pages of the configured panels and their applets, from Panel.conf and the modules'
// metadata. Shared by Forest Settings and the main menu's search, which loads no modules.
namespace panelpages {

// JSON metadata of a panel_page_interface module: {"applet": "clock", "name": "Clock", "icon": "...",
// "keywords": [...]}. Without "applet", it makes the pages of
// the panels themselves and the list of them.
struct Module {
    QString file;
    settings_page_info info; // path is empty
};

struct Page {
    panel_page_context context;
    settings_page_info info;
    QString file;       // module to create it with
    QString panelTitle; // empty except for applets when there are several panels

    // Stays the same when an applet moves to another panel. Empty for the list of panels.
    QString id() const { return context.applet_id.isEmpty() ? context.panel_id : context.applet_id; }
};

// Lists the panels.
constexpr char root[] = "panels";

inline QString panelPath(const QString &panelId)
{
    return QLatin1String(root) + QLatin1Char('/') + panelId;
}

inline QString appletPath(const QString &panelId, const QString &appletId)
{
    return panelPath(panelId) + QLatin1Char('/') + appletId;
}

// "Top panel". Unique, as each edge has one.
inline QString panelTitle(const panelconfig::PanelEntry &panel)
{
    return panel.edge ? panelconfig::positionFromEdge(*panel.edge) + QStringLiteral(" panel")
                      : QStringLiteral("Hidden panel");
}

// As shown in Forest Settings: from the top edge to the bottom one.
inline QList<panelconfig::PanelEntry> ordered(QList<panelconfig::PanelEntry> panels)
{
    const auto rank = [](const panelconfig::PanelEntry &panel) {
        const QList<Qt::Edge> edges{Qt::TopEdge, Qt::LeftEdge, Qt::RightEdge, Qt::BottomEdge};
        return panel.edge ? edges.indexOf(*panel.edge) : edges.size();
    };
    std::stable_sort(panels.begin(), panels.end(), [rank](const auto &a, const auto &b) { return rank(a) < rank(b); });
    return panels;
}

// "Clock 2" if the panel has several clocks, otherwise "Clock".
inline QString appletTitle(const QString &displayName, const QList<panelconfig::PluginEntry> &applets, int index)
{
    int number = 0;
    int count = 0;
    for (int i = 0; i < applets.size(); ++i) {
        if (applets.at(i).name != applets.at(index).name)
            continue;
        ++count;
        if (i <= index)
            ++number;
    }
    return count > 1 ? displayName + QLatin1Char(' ') + QString::number(number) : displayName;
}

// Keyed by applet name; the panel's own is under "".
inline QHash<QString, Module> scanModules(const QString &dir)
{
    QHash<QString, Module> modules;
    const QDir moduleDir(dir);
    for (const QString &file : moduleDir.entryList({QStringLiteral("*.so")}, QDir::Files, QDir::Name)) {
        const QString path = moduleDir.filePath(file);
        const auto metadata = pluginloader::readMetadata(path, QLatin1String(FOREST_PANEL_PAGE_IID));
        if (!metadata)
            continue;
        modules.insert(metadata->value(QLatin1String("applet")).toString(),
                       {path, {QString(), metadata->value(QLatin1String("name")).toString(),
                               metadata->value(QLatin1String("icon")).toString(),
                               metadata->value(QLatin1String("order")).toInt(),
                               metadata->value(QLatin1String("keywords")).toVariant().toStringList()}});
    }
    return modules;
}

// The list of panels, then each panel's page, followed by those of its applets in panel order.
inline QList<Page> pages(const QList<panelconfig::PanelEntry> &config, const QHash<QString, Module> &modules)
{
    QList<Page> list;
    const QList<panelconfig::PanelEntry> panels = ordered(config);
    const Module panelModule = modules.value(QString());
    if (!panelModule.file.isEmpty()) {
        const QString path = QLatin1String(root);
        const QString icon = QStringLiteral("cairo-dock"); // Papirus has it, other themes may not
        list.append({{path, {}, {}},
                     {path, settingspages::categoryTitle(path), QIcon::hasThemeIcon(icon) ? icon : panelModule.info.icon, 0,
                      {QStringLiteral("panel"), QStringLiteral("dock"), QStringLiteral("add"), QStringLiteral("remove")}},
                     panelModule.file, {}});
    }
    for (int p = 0; p < panels.size(); ++p) {
        const panelconfig::PanelEntry &panel = panels.at(p);
        const QString title = panelTitle(panel);
        if (!panelModule.file.isEmpty()) {
            Page page{{panelPath(panel.id), panel.id, {}}, panelModule.info, panelModule.file, {}};
            page.info.path = page.context.path;
            page.info.name = title;
            page.info.order = p;
            list.append(page);
        }
        for (int i = 0; i < panel.applets.size(); ++i) {
            const panelconfig::PluginEntry &applet = panel.applets.at(i);
            const auto module = modules.constFind(applet.name);
            if (module == modules.cend())
                continue;
            Page page{{appletPath(panel.id, applet.id), panel.id, applet.id}, module->info, module->file,
                      panels.size() > 1 ? title : QString()};
            page.info.path = page.context.path;
            page.info.name = appletTitle(module->info.name, panel.applets, i);
            page.info.order = i;
            list.append(page);
        }
    }
    return list;
}

// For search results, where nothing else tells which panel an applet is on.
inline QList<settings_page_info> searchPages(const QList<Page> &pages)
{
    QList<settings_page_info> infos;
    for (const Page &page : pages) {
        infos.append(page.info);
        if (!page.panelTitle.isEmpty())
            infos.last().name += QStringLiteral(" – ") + page.panelTitle;
    }
    return infos;
}

} // namespace panelpages

#endif // PANELPAGES_H
