// SPDX-License-Identifier: LGPL-3.0-or-later

#include "iconwatcher.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QPixmapCache>

#include <fcntl.h>
#include <sys/stat.h>

#include <algorithm>

namespace {

QStringList hicolorDirs()
{
    QStringList dirs;
    for (const QString &root : QIcon::themeSearchPaths()) {
        const QString dir = root + QStringLiteral("/hicolor");
        if (!root.startsWith(QLatin1Char(':')) && QFileInfo(dir).isDir())
            dirs.append(dir);
    }
    return dirs;
}

// hicolor/48x48 and hicolor/48x48/apps
QStringList iconDirs(const QString &themeDir)
{
    QStringList dirs;
    for (const QFileInfo &size : QDir(themeDir).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        dirs.append(size.filePath());
        for (const QFileInfo &context : QDir(size.filePath()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
            dirs.append(context.filePath());
    }
    return dirs;
}

// libqtxdg trusts a loaded icon-theme.cache until the theme directory itself
// changes, so touch that (as the icon theme spec asks of installers).
bool touchIfCacheStale(const QString &themeDir)
{
    const QFileInfo cache(themeDir + QStringLiteral("/icon-theme.cache"));
    if (!cache.exists() || cache.lastModified() < QFileInfo(themeDir).lastModified())
        return false;
    const QStringList dirs = iconDirs(themeDir);
    const bool stale = std::any_of(dirs.cbegin(), dirs.cend(), [&cache](const QString &dir) {
        return cache.lastModified() < QFileInfo(dir).lastModified();
    });
    return stale && ::utimensat(AT_FDCWD, QFile::encodeName(themeDir).constData(), nullptr, 0) == 0;
}

} // namespace

IconWatcher::IconWatcher(QObject *parent) : QObject(parent)
{
    m_timer.setSingleShot(true);
    m_timer.setInterval(500);
    connect(&m_timer, &QTimer::timeout, this, &IconWatcher::refresh);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_timer, qOverload<>(&QTimer::start));
    watch();
}

void IconWatcher::watch()
{
    QStringList dirs = hicolorDirs();
    for (const QString &themeDir : hicolorDirs()) {
        // Package managers update the theme directory itself; people copying files don't.
        if (QFileInfo(themeDir).isWritable())
            dirs += iconDirs(themeDir);
    }
    for (const QString &root : QIcon::themeSearchPaths()) {
        if (!root.startsWith(QLatin1Char(':')) && QFileInfo(root).isDir())
            dirs.append(root);
    }
    const QStringList watched = m_watcher.directories();
    dirs.removeIf([&watched](const QString &dir) { return watched.contains(dir); });
    if (!dirs.isEmpty())
        m_watcher.addPaths(dirs);
}

void IconWatcher::refresh()
{
    QIcon::setThemeSearchPaths({}); // back to the defaults; also makes loaded icons look themselves up again
    watch(); // before the lookups, so nothing added in between is missed

    bool touched = false;
    for (const QString &themeDir : hicolorDirs())
        touched |= touchIfCacheStale(themeDir);
    if (touched) {
        m_timer.start(); // libqtxdg has to see the touch first
        return;
    }

    QPixmapCache::clear(); // keyed by file name, so replaced icons would stay
    emit changed();
}
