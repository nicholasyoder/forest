// SPDX-License-Identifier: LGPL-3.0-or-later

#include "iconresolver.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QStandardPaths>
#include <QTextStream>
#include <qt6xdg/XdgDesktopFile>

namespace {

struct DesktopEntryMeta {
    QString startupWmClass;
    bool noDisplay = false;
    bool hidden = false;
};

DesktopEntryMeta readDesktopEntryMeta(const QString &path){
    DesktopEntryMeta meta;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return meta;

    bool inEntry = false;
    QTextStream in(&file);
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#'))
            continue;
        if (line.startsWith('[') && line.endsWith(']')) {
            if (inEntry)
                break;
            inEntry = (line == QLatin1String("[Desktop Entry]"));
            continue;
        }
        if (!inEntry)
            continue;
        const qsizetype eq = line.indexOf('=');
        if (eq <= 0)
            continue;
        const QString key = line.left(eq).trimmed();
        const QString val = line.mid(eq + 1).trimmed();
        if (key == QLatin1String("StartupWMClass"))
            meta.startupWmClass = val;
        else if (key == QLatin1String("NoDisplay"))
            meta.noDisplay = (val.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
        else if (key == QLatin1String("Hidden"))
            meta.hidden = (val.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
    }
    return meta;
}

QString findDesktopFile(const QString &appId){
    QString id = appId;
    if (id.endsWith(QLatin1String(".desktop")))
        id.chop(8);
    if (id.isEmpty())
        return {};

    const QStringList appDirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);

    // Prefer visible entries over NoDisplay=true so a visible StartupWMClass
    // match beats a hidden system entry sharing the same bare app_id.
    QString noDisplayExact;
    if (!id.contains('/') && !id.contains('\\')) {
        QStringList exactNames{id + QStringLiteral(".desktop")};
        const QString lower = id.toLower() + QStringLiteral(".desktop");
        if (lower != exactNames.first())
            exactNames.append(lower);

        for (const QString &filename : exactNames) {
            for (const QString &dir : appDirs) {
                const QString path = dir + QLatin1Char('/') + filename;
                if (!QFileInfo::exists(path))
                    continue;
                const DesktopEntryMeta meta = readDesktopEntryMeta(path);
                if (!meta.hidden) {
                    if (!meta.noDisplay)
                        return path;
                    if (noDisplayExact.isEmpty())
                        noDisplayExact = path;
                }
                break;
            }
        }
    }

    QString visibleWmCi;
    QString noDisplayWmExact;
    QString noDisplayWmCi;
    QSet<QString> seenNames;
    for (const QString &dir : appDirs) {
        QDir applicationsDir(dir);
        if (!applicationsDir.exists())
            continue;
        const QFileInfoList entries = applicationsDir.entryInfoList(
            QStringList{QStringLiteral("*.desktop")}, QDir::Files, QDir::Name);
        for (const QFileInfo &info : entries) {
            const QString name = info.fileName();
            if (seenNames.contains(name))
                continue;
            seenNames.insert(name);

            const DesktopEntryMeta meta = readDesktopEntryMeta(info.absoluteFilePath());
            if (meta.hidden || meta.startupWmClass.isEmpty())
                continue;

            const bool exactWm = (meta.startupWmClass == id);
            if (!exactWm && meta.startupWmClass.compare(id, Qt::CaseInsensitive) != 0)
                continue;

            if (!meta.noDisplay) {
                if (exactWm)
                    return info.absoluteFilePath();
                if (visibleWmCi.isEmpty())
                    visibleWmCi = info.absoluteFilePath();
            } else if (exactWm) {
                if (noDisplayWmExact.isEmpty())
                    noDisplayWmExact = info.absoluteFilePath();
            } else if (noDisplayWmCi.isEmpty()) {
                noDisplayWmCi = info.absoluteFilePath();
            }
        }
    }

    if (!visibleWmCi.isEmpty())
        return visibleWmCi;
    if (!noDisplayExact.isEmpty())
        return noDisplayExact;
    if (!noDisplayWmExact.isEmpty())
        return noDisplayWmExact;
    return noDisplayWmCi;
}

} // namespace

QIcon iconresolver::iconForAppId(const QString &appId){
    QIcon fallback = QIcon::fromTheme(appId, QIcon::fromTheme("application-x-executable"));

    if (appId.isEmpty())
        return fallback;

    const QString desktopFilePath = findDesktopFile(appId);
    if (desktopFilePath.isEmpty())
        return fallback;

    XdgDesktopFile deskfile;
    deskfile.load(desktopFilePath);
    return deskfile.icon(fallback);
}
