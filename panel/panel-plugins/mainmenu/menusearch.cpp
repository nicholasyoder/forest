// SPDX-License-Identifier: LGPL-3.0-or-later

#include "menusearch.h"
#include "appusage.h"
#include "calculator.h"
#include "topleveltracker.h"

#include <QCoreApplication>
#include <QLocale>

#include <algorithm>
#include <limits>
#include <tuple>

using namespace searchmatch;

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("MenuSearch", text);
}

struct Hit
{
    Tier tier;
    double rank;
    const MenuEntry *entry;
};

bool better(const Hit &a, const Hit &b)
{
    if (a.tier != b.tier)
        return a.tier < b.tier;
    if (a.entry->kind != b.entry->kind)
        return a.entry->kind < b.entry->kind;
    if (a.rank != b.rank)
        return a.rank > b.rank;
    const int byName = a.entry->text.compare(b.entry->text, Qt::CaseInsensitive);
    if (byName != 0)
        return byName < 0;
    // Unlabelled namesakes (normal packages) first.
    return std::tie(a.entry->detail, a.entry->key) < std::tie(b.entry->detail, b.entry->key);
}

} // namespace

MenuEntry MenuSearch::appEntry(const AppEntry &app)
{
    return {MenuEntry::App, app.id, app.name, app.label, {}, app.file, {}};
}

void MenuSearch::setApps(const QList<AppEntry> &apps)
{
    m_appCandidates.clear();
    for (const AppEntry &app : apps) {
        QStringList terms = app.file.localizedValue(QStringLiteral("Keywords")).toString().split(QLatin1Char(';'));
        terms.append(app.file.localizedValue(QStringLiteral("GenericName")).toString());
        const QString untranslated = app.file.value(QStringLiteral("Name")).toString();
        if (untranslated != app.name)
            terms.append(untranslated);
        m_appCandidates.append({appEntry(app), Target(app.name, app.command, terms, app.file.comment())});
    }
}

void MenuSearch::setSettingsPages(const QList<settings_page_info> &pages)
{
    m_pageCandidates.clear();
    for (const settings_page_info &page : pages) {
        const QString category = settingspages::categoryTitle(page.path);
        const QString detail = category == page.name ? tr("Settings") : tr("Settings · %1").arg(category);
        m_pageCandidates.append({{MenuEntry::SettingsPage, QLatin1String("settings:") + page.path, page.name, detail,
                                  QIcon::fromTheme(page.icon), {}, {}},
                                 Target(page.name, {}, page.keywords)});
    }
}

QList<MenuSearch::Candidate> MenuSearch::windowCandidates() const
{
    QList<Candidate> candidates;
    if (!m_windows)
        return candidates;
    for (ForeignToplevelHandle *window : m_windows->toplevels()) {
        if (!window->isReady())
            continue;
        const AppEntry *app = m_apps ? m_apps->app(m_apps->findDesktopId(window->appId())) : nullptr;
        const QString appName = app ? app->name : window->appId();
        const QString title = window->title().simplified();
        candidates.append({{MenuEntry::Window, QStringLiteral("window:%1").arg(quintptr(window)),
                            title.isEmpty() ? appName : title, tr("Open window"),
                            m_apps ? m_apps->iconForAppId(window->appId()) : QIcon(), {}, window},
                           Target(title.isEmpty() ? appName : title, app ? app->command : QString(), {appName})});
    }
    return candidates;
}

QList<MenuEntry> MenuSearch::search(const QString &text) const
{
    const Query query(text);
    const QList<Candidate> windows = windowCandidates();
    QList<Hit> hits;
    const auto collect = [&](const QList<Candidate> &candidates, Tier worst) {
        for (const Candidate &candidate : candidates) {
            const Tier tier = match(candidate.target, query);
            if (tier > worst)
                continue;
            const bool ranked = m_usage && candidate.entry.kind == MenuEntry::App;
            hits.append({tier, ranked ? m_usage->rank(candidate.entry.key) : -std::numeric_limits<double>::infinity(),
                         &candidate.entry});
        }
    };
    collect(m_appCandidates, CommentPrefix);
    // Loose guesses are only worth showing for apps.
    collect(m_pageCandidates, Typo);
    collect(windows, TermPrefix);
    std::sort(hits.begin(), hits.end(), better);

    QList<MenuEntry> results;
    const QString decimalPoint = QLocale().decimalPoint();
    const QChar point = decimalPoint.size() == 1 ? decimalPoint.front() : QLatin1Char('.');
    if (const auto value = calculator::evaluate(text, point)) {
        results.append({MenuEntry::Calculation, QStringLiteral("calculation"), calculator::format(*value, point),
                        tr("Copy result"), QIcon::fromTheme(QStringLiteral("accessories-calculator")), {}, {}});
    }
    for (const Hit &hit : std::as_const(hits))
        results.append(*hit.entry);
    return results;
}
