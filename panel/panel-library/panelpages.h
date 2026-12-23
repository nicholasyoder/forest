// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELPAGES_H
#define PANELPAGES_H

#include <QDir>
#include <QHash>
#include <QList>
#include <QString>

#include "panelconfig.h"
#include "pluginloader.h"
#include "settings_plugin_interface.h"

// The settings pages of the configured panels and their applets, from Panel.conf and the modules'
// metadata. Shared by Forest Settings and the main menu's search, which loads no modules.
namespace panelpages {

// JSON metadata of a panel_page_interface module: {"applet": "clock", "name": "Clock", "icon": "...",
// "keywords": [...]}. Without "applet", it's the page of the panel itself.
struct Module {
    QString file;
    settings_page_info info; // path is empty
};

struct Page {
    panel_page_context context;
    settings_page_info info;
    QString file;       // module to create it with
    QString panelTitle; // empty for panels, and when there's only one

    // Stays the same when an applet moves to another panel.
    QString id() const { return context.applet_id.isEmpty() ? context.panel_id : context.applet_id; }
};

inline QString panelPath(const QString &panelId)
{
    return QStringLiteral("desktop/") + panelId;
}

inline QString appletPath(const QString &panelId, const QString &appletId)
{
    return panelPath(panelId) + QLatin1Char('/') + appletId;
}

// "Panel 2" if there are several.
inline QString panelTitle(const QString &name, int index, int count)
{
    return count > 1 ? name + QLatin1Char(' ') + QString::number(index + 1) : name;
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

// Each panel's page, followed by those of its applets in panel order.
inline QList<Page> pages(const QList<panelconfig::PanelEntry> &panels, const QHash<QString, Module> &modules)
{
    QList<Page> list;
    const Module panelModule = modules.value(QString());
    for (int p = 0; p < panels.size(); ++p) {
        const panelconfig::PanelEntry &panel = panels.at(p);
        const QString title = panelTitle(panelModule.info.name, p, panels.size());
        if (!panelModule.file.isEmpty()) {
            Page page{{panelPath(panel.id), panel.id, {}}, panelModule.info, panelModule.file, {}};
            page.info.path = page.context.path;
            page.info.name = title;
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
