// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MENUSEARCH_H
#define MENUSEARCH_H

#include <QList>
#include <QString>

#include "appindex.h"
#include "menumodel.h"
#include "searchmatch.h"
#include "settingspageinfo.h"

class AppUsage;
class ToplevelTracker;

// Ranked results from installed apps, settings pages, open windows and the calculator.
class MenuSearch
{
public:
    // Any of these may be null.
    MenuSearch(AppIndex *apps, const AppUsage *usage, const ToplevelTracker *windows)
        : m_apps(apps), m_usage(usage), m_windows(windows) {}

    void setApps(const QList<AppEntry> &apps);
    void setSettingsPages(const QList<settings_page_info> &pages);

    QList<MenuEntry> search(const QString &text) const;

    static MenuEntry appEntry(const AppEntry &app);

private:
    struct Candidate
    {
        MenuEntry entry;
        searchmatch::Target target;
    };

    QList<Candidate> windowCandidates() const;

    AppIndex *m_apps;
    const AppUsage *m_usage;
    const ToplevelTracker *m_windows;
    QList<Candidate> m_appCandidates;
    QList<Candidate> m_pageCandidates;
};

#endif // MENUSEARCH_H
