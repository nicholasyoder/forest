// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SETTINGSPAGEINFO_H
#define SETTINGSPAGEINFO_H

#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include "pluginloader.h"

// One entry of a settings plugin's JSON metadata, readable without loading the plugin:
// {"pages": [{"path": "desktop/icons", "name": "Icons", "icon": "...", "order": 20, "keywords": [...]}]}
struct settings_page_info {
    QString path; // "<category>/[<parent>/...]<page>": deep link and placement
    QString name;
    QString icon;
    int order = 0;
    QStringList keywords;
};

struct settings_category_info {
    QString id, title, icon;
};

namespace settingspages {

// Tree order. Plugins only name the ID; unknown IDs land in "other".
inline const QList<settings_category_info> &categories() {
    static const QList<settings_category_info> list = {
        {"system", "System", "computer"},
        {"appearance", "Appearance", "preferences-desktop-theme"},
        {"desktop", "Desktop", "preferences-desktop"},
        {"panels", "Panels", "preferences-desktop"}, // has its own page and icon, see panelpages.h
        {"displays", "Displays", "preferences-desktop-display"},
        {"input", "Input & Hotkeys", "preferences-desktop-keyboard"},
        {"notifications", "Notifications", "preferences-desktop-notifications"},
        {"power", "Power & Lock", "system-lock-screen"},
        {"session", "Session & Startup", "preferences-system-session"},
        {"other", "Other", "preferences-other"},
    };
    return list;
}

inline QString categoryTitle(const QString &path) {
    const QString id = path.section('/', 0, 0);
    for (const settings_category_info &category : categories()) {
        if (category.id == id)
            return category.title;
    }
    return categories().last().title;
}

inline QList<settings_page_info> fromMetadata(const QJsonObject &metadata) {
    QList<settings_page_info> pages;
    const QJsonArray array = metadata.value(QLatin1String("pages")).toArray();
    for (const QJsonValue &value : array) {
        const QJsonObject page = value.toObject();
        pages.append({page.value(QLatin1String("path")).toString(),
                      page.value(QLatin1String("name")).toString(),
                      page.value(QLatin1String("icon")).toString(),
                      page.value(QLatin1String("order")).toInt(),
                      page.value(QLatin1String("keywords")).toVariant().toStringList()});
    }
    return pages;
}

// Pages of every settings plugin in dir; no plugin is loaded.
inline QList<settings_page_info> scan(const QString &dir, QLatin1String iid) {
    QList<settings_page_info> pages;
    const QDir pluginDir(dir);
    for (const QString &file : pluginDir.entryList({"*.so"}, QDir::Files, QDir::Name)) {
        if (const auto metadata = pluginloader::readMetadata(pluginDir.filePath(file), iid))
            pages += fromMetadata(*metadata);
    }
    return pages;
}

} // namespace settingspages

#endif // SETTINGSPAGEINFO_H
