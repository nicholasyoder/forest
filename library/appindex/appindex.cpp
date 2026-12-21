// SPDX-License-Identifier: LGPL-3.0-or-later

#include "appindex.h"

#include "execcommand.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>

namespace {

const QLatin1String desktopSuffix(".desktop");

QString nearestExistingAncestor(const QString &path)
{
    QString dir = path;
    while (!QFileInfo::exists(dir)) {
        const QString parent = QFileInfo(dir).path();
        if (parent == dir)
            break;
        dir = parent;
    }
    return dir;
}

QString withoutSuffix(const QString &id)
{
    return id.endsWith(desktopSuffix) ? id.chopped(desktopSuffix.size()) : id;
}

bool same(const QString &a, const QString &b)
{
    return a.compare(b, Qt::CaseInsensitive) == 0;
}

// "kate" for "org.kde.kate"; empty unless id looks like reverse DNS.
QString reverseDnsName(const QString &id)
{
    if (id.count(QLatin1Char('.')) < 2)
        return {};
    const QString last = id.section(QLatin1Char('.'), -1);
    return !last.isEmpty() && last.at(0).isLetter() ? last : QString();
}

// How the app was installed, or empty for a normal package.
QString originName(const AppEntry &app)
{
    const QStringList args = app.file.expandExecString();
    if (app.file.contains(QStringLiteral("X-Flatpak")))
        return AppIndex::tr("Flatpak");
    if (app.file.contains(QStringLiteral("X-SnapInstanceName")))
        return AppIndex::tr("Snap");
    for (const QString &arg : args) {
        if (arg.endsWith(QLatin1String(".AppImage"), Qt::CaseInsensitive))
            return AppIndex::tr("AppImage");
        if (arg.startsWith(QLatin1String("--app-id=")) || arg.startsWith(QLatin1String("--app=")))
            return AppIndex::tr("Web app");
    }
    return {};
}

} // namespace

AppIndex::AppIndex(QObject *parent)
    : AppIndex(QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation), parent)
{
}

AppIndex::AppIndex(const QStringList &dirs, QObject *parent) : QObject(parent)
{
    for (const QString &dir : dirs)
        m_dirs.append(QDir::cleanPath(dir));
    m_dirs.removeDuplicates();

    m_reloadTimer.setSingleShot(true);
    m_reloadTimer.setInterval(250);
    connect(&m_reloadTimer, &QTimer::timeout, this, &AppIndex::reload);
    m_retryTimer.setSingleShot(true);
    m_retryTimer.setInterval(10000);
    connect(&m_retryTimer, &QTimer::timeout, this, &AppIndex::retryWatches);

    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &AppIndex::onDirectoryChanged);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_reloadTimer, qOverload<>(&QTimer::start));
}

const QList<AppEntry> &AppIndex::apps()
{
    if (!m_loaded)
        load();
    return m_apps;
}

const AppEntry *AppIndex::app(const QString &id)
{
    const QList<AppEntry> &all = apps();
    const auto it = m_byId.constFind(id);
    return it == m_byId.cend() ? nullptr : &all.at(*it);
}

void AppIndex::onDirectoryChanged(const QString &path)
{
    // Ancestors of missing dirs (e.g. ~/.local/share) change for unrelated reasons.
    if (!m_scannedDirs.contains(path)) {
        bool relevant = false;
        for (auto it = m_missingDirs.cbegin(); it != m_missingDirs.cend() && !relevant; ++it)
            relevant = nearestExistingAncestor(it.key()) != it.value();
        if (!relevant)
            return;
    }
    m_reloadTimer.start();
}

void AppIndex::reload()
{
    load();
    emit changed();
}

void AppIndex::watch(const QStringList &paths)
{
    if (!paths.isEmpty())
        m_unwatched += m_watcher.addPaths(paths);
}

void AppIndex::retryWatches()
{
    QStringList existing;
    for (const QString &path : std::as_const(m_unwatched)) {
        if (QFileInfo::exists(path))
            existing.append(path);
    }
    m_unwatched.clear();
    watch(existing);
    if (m_unwatched.size() < existing.size())
        m_reloadTimer.start(); // may have changed while unwatched
    else if (!m_unwatched.isEmpty())
        m_retryTimer.start();
}

void AppIndex::scanDir(const QString &dir, QSet<QString> &visited, QStringList &files)
{
    const QString canonical = QFileInfo(dir).canonicalFilePath();
    if (canonical.isEmpty() || visited.contains(canonical))
        return;
    visited.insert(canonical);

    // Watch before listing, so nothing added in between is missed.
    if (!m_scannedDirs.contains(canonical)) {
        m_scannedDirs.insert(canonical);
        watch({canonical});
    }

    const QFileInfoList entries =
        QDir(dir).entryInfoList(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &info : entries) {
        if (info.isDir())
            scanDir(info.filePath(), visited, files);
        else if (info.fileName().endsWith(desktopSuffix))
            files.append(info.filePath());
    }
}

void AppIndex::load()
{
    m_loaded = true;
    m_reloadTimer.stop();
    m_retryTimer.stop();

    // Rebuild every watch: one on a replaced file can silently keep following the old inode.
    const QStringList watched = m_watcher.files() + m_watcher.directories();
    if (!watched.isEmpty())
        m_watcher.removePaths(watched);
    m_unwatched.clear();
    m_scannedDirs.clear();
    m_missingDirs.clear();

    QList<std::pair<QString, QString>> found; // desktop ID, path
    QSet<QString> seen;
    QSet<QString> targets;
    for (const QString &root : std::as_const(m_dirs)) {
        if (!QFileInfo(root).isDir()) {
            m_missingDirs.insert(root, nearestExistingAncestor(root));
            continue;
        }
        QSet<QString> visited;
        QStringList files;
        scanDir(root, visited, files);
        for (const QString &path : std::as_const(files)) {
            targets.insert(QFileInfo(path).canonicalFilePath());
            const QString id = QDir(root).relativeFilePath(path).replace(QLatin1Char('/'), QLatin1Char('-'));
            // Claimed even if the entry turns out hidden: that's how a user's
            // Hidden=true copy removes a system app.
            if (!seen.contains(id)) {
                seen.insert(id);
                found.append({id, path});
            }
        }
    }
    targets.remove(QString());
    watch(targets.values());

    QSet<QString> ancestors(m_missingDirs.cbegin(), m_missingDirs.cend());
    ancestors.subtract(m_scannedDirs);
    watch(ancestors.values());
    if (!m_unwatched.isEmpty())
        m_retryTimer.start();

    m_apps.clear();
    for (const auto &[id, path] : std::as_const(found)) {
        AppEntry entry;
        if (!entry.file.load(path) || entry.file.value(QStringLiteral("Hidden")).toBool())
            continue;
        entry.id = id;
        entry.name = entry.file.name();
        entry.command = appindex::commandName(entry.file.expandExecString());
        entry.startupWmClass = entry.file.value(QStringLiteral("StartupWMClass")).toString();
        entry.visible = entry.file.isShown(QStringLiteral("Forest"));
        m_apps.append(entry);
    }
    std::sort(m_apps.begin(), m_apps.end(), [](const AppEntry &a, const AppEntry &b) {
        const int order = a.name.compare(b.name, Qt::CaseInsensitive);
        return order != 0 ? order < 0 : a.id < b.id;
    });
    labelDuplicateNames();

    m_byId.clear();
    for (qsizetype i = 0; i < m_apps.size(); ++i)
        m_byId.insert(m_apps.at(i).id, i);
}

void AppIndex::labelDuplicateNames()
{
    QHash<QString, QList<qsizetype>> byName;
    for (qsizetype i = 0; i < m_apps.size(); ++i) {
        if (m_apps.at(i).visible)
            byName[m_apps.at(i).name.toCaseFolded()].append(i);
    }

    // The first kind of label that differs for every app in the group; IDs always do.
    using Labeller = QString (*)(const AppEntry &);
    static constexpr Labeller labellers[] = {
        [](const AppEntry &e) { return e.file.localizedValue(QStringLiteral("GenericName")).toString(); },
        originName,
        [](const AppEntry &e) { return e.command; },
        [](const AppEntry &e) { return withoutSuffix(e.id); },
    };
    for (const QList<qsizetype> &group : std::as_const(byName)) {
        if (group.size() < 2)
            continue;
        for (const Labeller labeller : labellers) {
            QStringList labels;
            for (const qsizetype i : group)
                labels.append(labeller(m_apps.at(i)));
            if (QSet<QString>(labels.cbegin(), labels.cend()).size() < group.size())
                continue;
            for (qsizetype i = 0; i < group.size(); ++i)
                m_apps[group.at(i)].label = labels.at(i);
            break;
        }
    }
}

QString AppIndex::findDesktopId(const QString &appId)
{
    const QString bare = withoutSuffix(appId);
    if (bare.isEmpty())
        return {};

    // A visible ID or StartupWMClass match beats a NoDisplay one of either kind.
    // "org.telegram.desktop" is a whole ID, so try appId unstripped as well.
    const auto matchesId = [&](const AppEntry &e) {
        const QString id = withoutSuffix(e.id);
        return same(id, bare) || same(id, appId);
    };
    const auto matchesWmClass = [&](const AppEntry &e) {
        return !e.startupWmClass.isEmpty() && (same(e.startupWmClass, bare) || same(e.startupWmClass, appId));
    };
    const auto isExact = [&](const QString &value) { return value == bare || value == appId; };

    const QList<AppEntry> &all = apps();
    for (const bool visible : {true, false}) {
        QString idMatch;
        QString wmExact;
        QString wmMatch;
        for (const AppEntry &e : all) {
            if (e.visible != visible)
                continue;
            if (matchesId(e)) {
                if (isExact(withoutSuffix(e.id)))
                    return e.id;
                if (idMatch.isEmpty())
                    idMatch = e.id;
            } else if (matchesWmClass(e)) {
                QString &match = isExact(e.startupWmClass) ? wmExact : wmMatch;
                if (match.isEmpty())
                    match = e.id;
            }
        }
        for (const QString &match : {idMatch, wmExact, wmMatch}) {
            if (!match.isEmpty())
                return match;
        }
    }

    // Guesses: accepted only when they point at a single app.
    const auto unique = [&all](auto matches) {
        for (const bool visible : {true, false}) {
            QString found;
            int count = 0;
            for (const AppEntry &e : all) {
                if (e.visible == visible && matches(e)) {
                    found = e.id;
                    ++count;
                }
            }
            if (count > 0)
                return count == 1 ? found : QString();
        }
        return QString();
    };

    const QString appName = reverseDnsName(bare);
    const QString byName = unique([&](const AppEntry &e) {
        const QString id = withoutSuffix(e.id);
        const QString idName = reverseDnsName(id);
        return (!appName.isEmpty() && same(appName, id)) || (!idName.isEmpty() && same(idName, bare));
    });
    if (!byName.isEmpty())
        return byName;
    return unique([&](const AppEntry &e) { return same(e.command, bare); });
}

QIcon AppIndex::iconForAppId(const QString &appId)
{
    const QIcon fallback = QIcon::fromTheme(appId, QIcon::fromTheme(QStringLiteral("application-x-executable")));
    const AppEntry *entry = app(findDesktopId(appId));
    return entry ? entry->file.icon(fallback) : fallback;
}
