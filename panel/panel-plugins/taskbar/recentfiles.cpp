// SPDX-License-Identifier: LGPL-3.0-or-later

#include "recentfiles.h"

#include "execcommand.h"

#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QUrl>
#include <QXmlStreamReader>

#include <algorithm>

namespace {

const QLatin1String bookmarkNamespace("http://www.freedesktop.org/standards/desktop-bookmarks");
constexpr qint64 maxFileSize = 32 * 1024 * 1024;

QString localPath(const QString &href)
{
    const QUrl url(href);
    if (!url.isLocalFile() || (!url.host().isEmpty() && url.host() != QLatin1String("localhost")))
        return {};
    const QString path = url.path(QUrl::FullyDecoded);
    return path.startsWith(QLatin1Char('/')) && !path.contains(QChar(0)) ? path : QString();
}

// GLib shell-quotes the whole line: 'app %u', with inner quotes as '\''.
QString commandOf(QString exec)
{
    if (exec.size() > 1 && exec.startsWith(QLatin1Char('\'')) && exec.endsWith(QLatin1Char('\'')))
        exec = exec.mid(1, exec.size() - 2).replace(QLatin1String("'\\''"), QLatin1String("\""));
    return appindex::commandName(QProcess::splitCommand(exec));
}

QDateTime timeAttribute(const QXmlStreamAttributes &attributes, QLatin1String name)
{
    return QDateTime::fromString(attributes.value(name).toString(), Qt::ISODateWithMs);
}

bool same(const QString &a, const QString &b)
{
    return !a.isEmpty() && a.compare(b, Qt::CaseInsensitive) == 0;
}

bool takesFiles(const XdgDesktopFile &app)
{
    const QString probe = QStringLiteral("/probe");
    return app.value(QStringLiteral("DBusActivatable")).toBool() || app.expandExecString({probe}).contains(probe);
}

} // namespace

QList<RecentFiles::Bookmark> RecentFiles::parse(QIODevice *device)
{
    QList<Bookmark> bookmarks;
    QXmlStreamReader xml(device);
    Bookmark current;
    bool isPrivate = false;
    while (!xml.atEnd()) {
        const QXmlStreamReader::TokenType token = xml.readNext();
        const bool plain = xml.namespaceUri().isEmpty() && xml.name() == QLatin1String("bookmark");
        if (token == QXmlStreamReader::StartElement) {
            const QXmlStreamAttributes attributes = xml.attributes();
            if (plain) {
                current = {localPath(attributes.value(QLatin1String("href")).toString()), {}, {}};
                const QDateTime modified = timeAttribute(attributes, QLatin1String("modified"));
                const QDateTime visited = timeAttribute(attributes, QLatin1String("visited"));
                current.used = !modified.isValid() || visited > modified ? visited : modified;
                isPrivate = false;
            } else if (xml.namespaceUri() == bookmarkNamespace) {
                if (xml.name() == QLatin1String("private")) {
                    isPrivate = true;
                } else if (xml.name() == QLatin1String("application")) {
                    current.apps.append({attributes.value(QLatin1String("name")).toString(),
                                         commandOf(attributes.value(QLatin1String("exec")).toString())});
                }
            }
        } else if (token == QXmlStreamReader::EndElement && plain) {
            if (!isPrivate && !current.path.isEmpty() && !current.apps.isEmpty())
                bookmarks.append(current);
            current = {};
        }
    }
    std::stable_sort(bookmarks.begin(), bookmarks.end(),
                     [](const Bookmark &a, const Bookmark &b) { return a.used > b.used; });
    return bookmarks;
}

void RecentFiles::load()
{
    const QString path = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QLatin1String("/recently-used.xbel");
    const QFileInfo info(path);
    const bool readable = info.isFile() && info.size() <= maxFileSize;
    const QDateTime modified = readable ? info.lastModified(QTimeZone::UTC) : QDateTime();
    const qint64 size = readable ? info.size() : -1;
    if (path == m_path && modified == m_modified && size == m_size)
        return;
    m_path = path;
    m_modified = modified;
    m_size = size;
    m_bookmarks.clear();
    QFile file(path);
    if (readable && file.open(QIODevice::ReadOnly))
        m_bookmarks = parse(&file);
}

QStringList RecentFiles::filesFor(const XdgDesktopFile &app, int limit)
{
    QStringList files;
    if (!app.isValid() || !takesFiles(app))
        return files;
    load();

    const QString id = QFileInfo(app.fileName()).completeBaseName();
    const QString name = app.value(QStringLiteral("Name")).toString();
    const QString localized = app.name();
    const QString command = appindex::commandName(app.expandExecString());
    const auto isApp = [&](const App &used) {
        if (same(used.name, id) || same(used.name, name) || same(used.name, localized))
            return true;
        // Generic openers say nothing about which app it was.
        if (used.command == QLatin1String("gio") || used.command == QLatin1String("xdg-open"))
            return false;
        return same(used.command, command) || same(used.command, id);
    };

    for (const Bookmark &bookmark : std::as_const(m_bookmarks)) {
        if (files.size() >= limit)
            break;
        if (std::any_of(bookmark.apps.cbegin(), bookmark.apps.cend(), isApp) && !files.contains(bookmark.path)
            && QFileInfo::exists(bookmark.path))
            files.append(bookmark.path);
    }
    return files;
}

QString RecentFiles::launchArgument(const XdgDesktopFile &app, const QString &path)
{
    // D-Bus activation takes URIs. libqtxdg also expands ~ and $VAR in arguments,
    // which an encoded URL survives (and %u/%U turn back into the path).
    if (!app.value(QStringLiteral("DBusActivatable")).toBool() && !path.contains(QLatin1Char('~'))
        && !path.contains(QLatin1Char('$')))
        return path;
    return QLatin1String("file://") + QString::fromLatin1(QUrl::toPercentEncoding(path, "/", "~$"));
}
