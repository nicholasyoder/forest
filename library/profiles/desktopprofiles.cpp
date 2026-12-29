// SPDX-License-Identifier: LGPL-3.0-or-later

#include "desktopprofiles.h"
#include "themeapply.h"

#include "desktopconfig.h"
#include "forestbus.h"
#include "panelconfig.h"
#include "quicklaunchconfig.h"
#include "settings_upgrade_manager.h"
#include "taskbarconfig.h"

#include <QColor>
#include <QCoreApplication>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMap>
#include <QPointer>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUuid>

#include <algorithm>
#include <forest-theme/foresttheme.h>

namespace desktopprofiles {

namespace {

constexpr char kProfileGroup[] = "Profile";
constexpr char kProfilesConf[] = "Profiles.conf";
constexpr char kActiveKey[] = "active";
constexpr char kDefaultMenuIcon[] = "org.forest.Forest";

const QStringList &taskbarGeneralKeys()
{
    static const QStringList keys = {
        QLatin1String(taskbarconfig::grouped),
        QLatin1String(taskbarconfig::openpins),
        QLatin1String(taskbarconfig::separator),
        QLatin1String(taskbarconfig::showpreviews),
        QLatin1String(taskbarconfig::previewsize),
        QLatin1String(taskbarconfig::elsewhere),
        QLatin1String(taskbarconfig::maxbuttonsize),
    };
    return keys;
}

QVariant taskbarDefaultValue(const QString &key)
{
    if (key == QLatin1String(taskbarconfig::grouped))
        return taskbarconfig::grouped_default;
    if (key == QLatin1String(taskbarconfig::openpins))
        return QLatin1String(taskbarconfig::openpins_default);
    if (key == QLatin1String(taskbarconfig::separator))
        return taskbarconfig::separator_default;
    if (key == QLatin1String(taskbarconfig::showpreviews))
        return taskbarconfig::showpreviews_default;
    if (key == QLatin1String(taskbarconfig::previewsize))
        return taskbarconfig::previewsize_default;
    if (key == QLatin1String(taskbarconfig::elsewhere))
        return QLatin1String(taskbarconfig::elsewhere_default);
    if (key == QLatin1String(taskbarconfig::maxbuttonsize))
        return taskbarconfig::maxbuttonsize_default;
    return {};
}

QStringList wallpaperKeys()
{
    return {
        QStringLiteral("desktop/") + QLatin1String(desktopconfig::wallpapertype),
        QStringLiteral("desktop/") + QLatin1String(desktopconfig::wallpaper),
        QStringLiteral("desktop/") + QLatin1String(desktopconfig::imagemode),
        QStringLiteral("desktop/") + QLatin1String(desktopconfig::wallpapercolor),
        QStringLiteral("desktop/") + QLatin1String(desktopconfig::slideshowdir),
        QStringLiteral("desktop/") + QLatin1String(desktopconfig::slideshowinterval),
        QStringLiteral("desktop/") + QLatin1String(desktopconfig::slideshowshuffle),
    };
}

QStringList fontKeys()
{
    return {
        QStringLiteral("fonts/ui_family"),
        QStringLiteral("fonts/ui_size"),
        QStringLiteral("fonts/ui_style"),
        QStringLiteral("fonts/fixed_family"),
        QStringLiteral("fonts/fixed_size"),
        QStringLiteral("fonts/fixed_style"),
    };
}

QString configFile(const QString &dir, const QString &name)
{
    return QDir(dir).filePath(name);
}

QString instanceConfPath(const QString &dir, const QString &appletId)
{
    return QDir(dir).filePath(QStringLiteral("panel/") + appletId + QStringLiteral(".conf"));
}

bool copyFileOverwrite(const QString &src, const QString &dst)
{
    QFile in(src);
    if (!in.open(QIODevice::ReadOnly))
        return false;
    QDir().mkpath(QFileInfo(dst).absolutePath());
    QSaveFile out(dst);
    if (!out.open(QIODevice::WriteOnly))
        return false;
    const QByteArray data = in.readAll();
    if (out.write(data) != data.size()) {
        out.cancelWriting();
        return false;
    }
    return out.commit();
}

bool copyDirectoryRecursive(const QString &srcPath, const QString &dstPath)
{
    const QDir srcDir(srcPath);
    if (!srcDir.exists())
        return false;
    if (!QDir().mkpath(dstPath))
        return false;
    const QFileInfoList entries = srcDir.entryInfoList(
        QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &entry : entries) {
        const QString target = QDir(dstPath).filePath(entry.fileName());
        if (entry.isDir()) {
            if (!copyDirectoryRecursive(entry.absoluteFilePath(), target))
                return false;
        } else if (entry.isFile()) {
            if (!copyFileOverwrite(entry.absoluteFilePath(), target))
                return false;
        }
    }
    return true;
}

bool hasAnyKey(const QSettings &conf, const QStringList &keys)
{
    for (const QString &key : keys) {
        if (conf.contains(key))
            return true;
    }
    return false;
}

QColor themeDefaultAccent(const QString &themesDir, const QString &themeName)
{
    return foresttheme::accentColor(themesDir, foresttheme::chain(themesDir, themeName));
}

QColor effectiveAccent(const QString &themesDir, const QString &themeName, const QString &rawAccent)
{
    const QColor c(rawAccent.trimmed());
    if (!c.isValid())
        return {};
    const QColor def = themeDefaultAccent(themesDir, themeName);
    if (def.isValid() && c.rgb() == def.rgb())
        return {};
    return QColor(c.red(), c.green(), c.blue());
}

QVector<int> parseVersion(const QString &v)
{
    QVector<int> parts;
    for (const QString &part : v.split(QLatin1Char('.')))
        parts.append(part.toInt());
    return parts;
}

bool isOlderVersion(const QString &stored, const QString &current)
{
    if (stored.isEmpty() || current.isEmpty() || stored == current)
        return false;
    return parseVersion(stored) < parseVersion(current);
}

QString canonicalVariant(const QVariant &v)
{
    if (!v.isValid())
        return {};
    if (v.typeId() == QMetaType::QStringList)
        return QStringLiteral("[") + v.toStringList().join(QChar(0x1f)) + QStringLiteral("]");
    if (v.typeId() == QMetaType::Bool)
        return v.toBool() ? QStringLiteral("true") : QStringLiteral("false");
    return v.toString();
}

QMap<QString, QString> readFlatSettingsMap(const QString &filePath)
{
    QMap<QString, QString> map;
    if (!QFileInfo::exists(filePath))
        return map;
    QSettings conf(filePath, QSettings::IniFormat);
    const QStringList keys = conf.allKeys();
    for (const QString &key : keys)
        map.insert(key, canonicalVariant(conf.value(key)));
    return map;
}

bool isQuicklaunchFile(const QString &filePath, const QString &baseId, const QSet<QString> &liveQuicklaunchIds)
{
    if (liveQuicklaunchIds.contains(baseId))
        return true;
    if (baseId.startsWith(QLatin1String("quicklaunch-")))
        return true;
    QSettings conf(filePath, QSettings::IniFormat);
    return conf.contains(QStringLiteral("launchers/size"));
}

bool themeExists(const QString &themesDir, const QString &themeName)
{
    if (themeName.isEmpty() || themeName.contains(QLatin1Char('/')) || themeName.contains(QLatin1Char('\\'))
        || themeName == QLatin1String(".") || themeName == QLatin1String("..")) {
        return false;
    }
    return QFileInfo::exists(QDir(themesDir).filePath(themeName + QStringLiteral("/theme.conf")));
}

bool appletExists(const QString &appletDir, const QString &name)
{
    if (panelconfig::isBuiltIn(name))
        return true;
    const QString libPath = panelconfig::appletLibraryPath(name, appletDir);
    return !libPath.isEmpty() && QFileInfo::exists(libPath);
}

struct PanelSnapshot {
    QString id;
    QString position;
    bool autohide = panelconfig::autohide_default;
    int autohideDelay = panelconfig::autohide_delay_default;
    QString length;
    QString alignment;
    std::optional<int> size;
    std::optional<int> textSize;
    QList<panelconfig::PluginEntry> applets;

    bool operator==(const PanelSnapshot &other) const
    {
        if (id != other.id || position.compare(other.position, Qt::CaseInsensitive) != 0
            || autohide != other.autohide || autohideDelay != other.autohideDelay
            || length != other.length || alignment != other.alignment
            || size != other.size || textSize != other.textSize
            || applets.size() != other.applets.size()) {
            return false;
        }
        for (qsizetype i = 0; i < applets.size(); ++i) {
            if (applets[i].name != other.applets[i].name || applets[i].id != other.applets[i].id)
                return false;
        }
        return true;
    }
};

QList<PanelSnapshot> readPanelSnapshots(QSettings &panelConf)
{
    QList<PanelSnapshot> result;
    const QList<panelconfig::PanelEntry> entries = panelconfig::readPanels(panelConf);
    result.reserve(entries.size());
    for (const panelconfig::PanelEntry &entry : entries) {
        PanelSnapshot snap;
        snap.id = entry.id;
        snap.applets = entry.applets;
        panelConf.beginGroup(entry.id);
        snap.position = panelconfig::positionFromEdge(
            panelconfig::edgeFromPosition(panelConf.value(QLatin1String(panelconfig::position),
                                                          QLatin1String(panelconfig::position_default)).toString()));
        snap.autohide = panelConf.value(QLatin1String(panelconfig::autohide), panelconfig::autohide_default).toBool();
        snap.autohideDelay = panelConf.value(QLatin1String(panelconfig::autohide_delay),
                                             panelconfig::autohide_delay_default).toInt();
        const QString len = panelConf.value(QLatin1String(panelconfig::length),
                                            QLatin1String(panelconfig::length_default)).toString();
        snap.length = (len == QLatin1String(panelconfig::length_contents))
            ? QLatin1String(panelconfig::length_contents) : QLatin1String(panelconfig::length_full);
        const QString align = panelConf.value(QLatin1String(panelconfig::alignment),
                                              QLatin1String(panelconfig::alignment_default)).toString();
        snap.alignment = (align == QLatin1String(panelconfig::alignment_start))
            ? QLatin1String(panelconfig::alignment_start)
            : (align == QLatin1String(panelconfig::alignment_end))
                ? QLatin1String(panelconfig::alignment_end)
                : QLatin1String(panelconfig::alignment_center);
        snap.size = panelconfig::readSize(panelConf, panelconfig::size);
        snap.textSize = panelconfig::readSize(panelConf, panelconfig::text_size);
        panelConf.endGroup();
        result.append(std::move(snap));
    }
    return result;
}

void writePanelSnapshots(QSettings &panelConf, const QList<PanelSnapshot> &panels)
{
    panelConf.clear();
    QStringList ids;
    ids.reserve(panels.size());
    for (const PanelSnapshot &p : panels)
        ids.append(p.id);
    panelConf.setValue(QLatin1String(panelconfig::panels), ids);

    for (const PanelSnapshot &p : panels) {
        panelConf.beginGroup(p.id);
        panelConf.setValue(QLatin1String(panelconfig::position), p.position);
        panelConf.setValue(QLatin1String(panelconfig::autohide), p.autohide);
        panelConf.setValue(QLatin1String(panelconfig::autohide_delay), p.autohideDelay);
        panelConf.setValue(QLatin1String(panelconfig::length), p.length);
        panelConf.setValue(QLatin1String(panelconfig::alignment), p.alignment);
        if (p.size)
            panelConf.setValue(QLatin1String(panelconfig::size), *p.size);
        if (p.textSize)
            panelConf.setValue(QLatin1String(panelconfig::text_size), *p.textSize);
        panelConf.endGroup();
        panelconfig::writeApplets(panelConf, p.id, p.applets);
    }
    panelConf.sync();
}

std::optional<ProfileInfo> readProfileInfo(const QString &id, const QString &dirPath, bool builtin)
{
    const QString confPath = configFile(dirPath, QStringLiteral("profile.conf"));
    if (!QFileInfo::exists(confPath))
        return std::nullopt;

    QSettings conf(confPath, QSettings::IniFormat);
    ProfileInfo info;
    info.id = id;
    info.dirPath = dirPath;
    info.builtin = builtin;
    info.isPrevious = (!builtin && id == QLatin1String(kPreviousProfileId));

    conf.beginGroup(QLatin1String(kProfileGroup));
    info.name = conf.value(QStringLiteral("name")).toString().trimmed();
    if (info.name.isEmpty())
        info.name = info.isPrevious ? QObject::tr("Previous setup") : id;
    info.description = conf.value(QStringLiteral("description")).toString().trimmed();
    info.version = conf.value(QStringLiteral("version")).toString().trimmed();
    if (conf.contains(QStringLiteral("order"))) {
        bool ok = false;
        const int ord = conf.value(QStringLiteral("order")).toInt(&ok);
        if (ok)
            info.order = ord;
    }
    info.isSnapshot = conf.value(QStringLiteral("snapshot"), false).toBool();
    info.includesFonts = conf.value(QStringLiteral("includes_fonts"), false).toBool();
    info.includesWallpaper = conf.value(QStringLiteral("includes_wallpaper"), false).toBool();
    conf.endGroup();

    info.includesFonts = info.includesFonts || hasAnyKey(conf, fontKeys());
    info.includesWallpaper = info.includesWallpaper || hasAnyKey(conf, wallpaperKeys());
    info.includesTheme = conf.contains(QStringLiteral("theme"))
        && !conf.value(QStringLiteral("theme")).toString().trimmed().isEmpty();
    info.includesAccent = conf.contains(QStringLiteral("accent_color"));
    info.includesIconTheme = conf.contains(QStringLiteral("icon_theme"))
        && !conf.value(QStringLiteral("icon_theme")).toString().trimmed().isEmpty();
    info.includesUiSize = conf.contains(QLatin1String(foresttheme::kUiSizeKey))
        || conf.contains(QLatin1String(foresttheme::kUiTextSizeKey));
    info.theme = conf.value(QStringLiteral("theme")).toString().trimmed();

    const QString panelPath = configFile(dirPath, QStringLiteral("Panel.conf"));
    if (QFileInfo::exists(panelPath)) {
        info.includesPanels = true;
        QSettings panelConf(panelPath, QSettings::IniFormat);
        info.panelCount = panelconfig::readPanels(panelConf).size();
    }
    return info;
}

struct PreparedProfile {
    ProfileInfo info;
    QString previousActiveId;
    std::unique_ptr<QTemporaryDir> tempDir;
    QString forestConfPath; // upgraded Forest.conf (or profile.conf if no upgrade needed)
    bool hasPanelConf = false;
    QList<PanelSnapshot> panels; // filtered to installed applets
    QStringList missingApplets;
    QString missingTheme;
};

std::optional<PreparedProfile> prepareProfile(const ProfileInfo &info, const Paths &paths, QString *error = nullptr)
{
    PreparedProfile prep;
    prep.info = info;
    prep.tempDir = std::make_unique<QTemporaryDir>();
    if (!prep.tempDir->isValid()) {
        if (error)
            *error = QObject::tr("Could not create a temporary directory.");
        return std::nullopt;
    }

    const QString workDir = prep.tempDir->path();
    if (!copyDirectoryRecursive(info.dirPath, workDir)) {
        if (error)
            *error = QObject::tr("Could not copy profile files.");
        return std::nullopt;
    }

    const QString profileConfPath = configFile(workDir, QStringLiteral("profile.conf"));
    {
        QSettings profileConf(profileConfPath, QSettings::IniFormat);
        prep.previousActiveId = profileConf.value(QStringLiteral("Profile/previous_active")).toString().trimmed();
    }

    const QString upgradedForestPath = configFile(workDir, QStringLiteral("Forest.conf"));
    if (isOlderVersion(info.version, paths.currentVersion)) {
        if (!copyFileOverwrite(profileConfPath, upgradedForestPath)) {
            if (error)
                *error = QObject::tr("Could not stage profile for upgrade.");
            return std::nullopt;
        }
        {
            QSettings forestConf(upgradedForestPath, QSettings::IniFormat);
            forestConf.setValue(QStringLiteral("version"), info.version);
            forestConf.sync();
        }
        SettingsUpgradeManager upgrader(nullptr, QString(), workDir);
        upgrader.upgrade_to_version(paths.currentVersion);
        prep.forestConfPath = upgradedForestPath;
    } else {
        prep.forestConfPath = profileConfPath;
    }

    // Re-check font/wallpaper inclusion after upgrades.
    {
        QSettings fconf(prep.forestConfPath, QSettings::IniFormat);
        prep.info.includesFonts = prep.info.includesFonts || hasAnyKey(fconf, fontKeys());
        prep.info.includesWallpaper = prep.info.includesWallpaper || hasAnyKey(fconf, wallpaperKeys());
        if (fconf.contains(QStringLiteral("theme"))) {
            const QString t = fconf.value(QStringLiteral("theme")).toString().trimmed();
            if (!t.isEmpty() && !themeExists(paths.themesDir, t))
                prep.missingTheme = t;
        }
    }

    const QString panelPath = configFile(workDir, QStringLiteral("Panel.conf"));
    if (QFileInfo::exists(panelPath)) {
        prep.hasPanelConf = true;
        QSettings panelConf(panelPath, QSettings::IniFormat);
        QList<PanelSnapshot> panels = readPanelSnapshots(panelConf);
        QSet<QString> missingSet;
        for (PanelSnapshot &panel : panels) {
            QList<panelconfig::PluginEntry> filtered;
            filtered.reserve(panel.applets.size());
            for (const panelconfig::PluginEntry &applet : panel.applets) {
                if (appletExists(paths.appletDir, applet.name)) {
                    filtered.append(applet);
                } else if (!missingSet.contains(applet.name)) {
                    missingSet.insert(applet.name);
                    prep.missingApplets.append(applet.name);
                }
            }
            panel.applets = std::move(filtered);
        }
        prep.panels = std::move(panels);
    }

    return prep;
}

bool atomicSwapDirectory(const QString &stagingDir, const QString &targetDir, QString *error)
{
    const QFileInfo targetInfo(targetDir);
    QDir parentDir(targetInfo.absolutePath());
    QString backupDir;

    if (targetInfo.exists()) {
        backupDir = parentDir.filePath(QStringLiteral(".") + targetInfo.fileName() + QStringLiteral(".bak.")
                                       + QUuid::createUuid().toString(QUuid::Id128));
        if (!parentDir.rename(targetDir, backupDir)) {
            if (error)
                *error = QObject::tr("Could not replace existing profile directory.");
            return false;
        }
    }

    if (!parentDir.rename(stagingDir, targetDir)) {
        if (!backupDir.isEmpty())
            parentDir.rename(backupDir, targetDir);
        if (error)
            *error = QObject::tr("Could not move new profile into place.");
        return false;
    }

    if (!backupDir.isEmpty())
        QDir(backupDir).removeRecursively();
    return true;
}

} // namespace

Paths Paths::standard()
{
    Paths p;
    p.systemProfilesDir = QStringLiteral("/usr/share/forest/profiles");
    p.userProfilesDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/forest/profiles");
    p.configDir = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + QStringLiteral("/Forest");
    p.themesDir = foresttheme::defaultDir();
    p.appletDir = panelconfig::defaultAppletDir();
    p.currentVersion = QStringLiteral(FOREST_VERSION);
    return p;
}

bool isValidProfileId(const QString &id)
{
    if (id.isEmpty() || id.startsWith(QLatin1Char('.')) || id == QLatin1String(".."))
        return false;
    return !id.contains(QLatin1Char('/')) && !id.contains(QLatin1Char('\\')) && !id.contains(QLatin1Char('\0'));
}

QList<ProfileInfo> list(const Paths &paths)
{
    QList<ProfileInfo> builtins;
    QList<ProfileInfo> users;
    std::optional<ProfileInfo> previous;
    QSet<QString> seenIds;

    auto scanDir = [&](const QString &root, bool isBuiltin) {
        const QDir dir(root);
        if (!dir.exists())
            return;
        for (const QString &entry : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            if (!isValidProfileId(entry) || seenIds.contains(entry))
                continue;
            auto info = readProfileInfo(entry, dir.filePath(entry), isBuiltin);
            if (!info)
                continue;
            seenIds.insert(entry);
            if (isBuiltin)
                builtins.append(*info);
            else if (info->isPrevious)
                previous = *info;
            else
                users.append(*info);
        }
    };

    scanDir(paths.systemProfilesDir, true);
    scanDir(paths.userProfilesDir, false);

    auto byName = [](const ProfileInfo &a, const ProfileInfo &b) {
        const int cmp = a.name.localeAwareCompare(b.name);
        return cmp != 0 ? cmp < 0 : a.id < b.id;
    };
    auto byOrderThenName = [&](const ProfileInfo &a, const ProfileInfo &b) {
        if (a.order != b.order)
            return a.order < b.order;
        return byName(a, b);
    };
    std::sort(builtins.begin(), builtins.end(), byOrderThenName);
    std::sort(users.begin(), users.end(), byName);

    QList<ProfileInfo> all;
    all.reserve(users.size() + builtins.size() + (previous ? 1 : 0));
    all += users;
    all += builtins;
    if (previous)
        all.append(*previous);
    return all;
}

std::optional<ProfileInfo> find(const QString &id, const Paths &paths)
{
    if (!isValidProfileId(id))
        return std::nullopt;
    const QString sysPath = QDir(paths.systemProfilesDir).filePath(id);
    if (auto info = readProfileInfo(id, sysPath, true))
        return info;
    const QString userPath = QDir(paths.userProfilesDir).filePath(id);
    return readProfileInfo(id, userPath, false);
}

QString activeProfileId(const Paths &paths)
{
    const QString filePath = configFile(paths.configDir, QLatin1String(kProfilesConf));
    if (!QFileInfo::exists(filePath))
        return {};
    QSettings conf(filePath, QSettings::IniFormat);
    const QString id = conf.value(QLatin1String(kActiveKey)).toString().trimmed();
    return isValidProfileId(id) ? id : QString();
}

void setActiveProfileId(const QString &id, const Paths &paths)
{
    QDir().mkpath(paths.configDir);
    QSettings conf(configFile(paths.configDir, QLatin1String(kProfilesConf)), QSettings::IniFormat);
    if (id.isEmpty())
        conf.remove(QLatin1String(kActiveKey));
    else
        conf.setValue(QLatin1String(kActiveKey), id);
    conf.sync();
}

QString generateId(const QString &name, const Paths &paths)
{
    QString slug;
    bool prevDash = false;
    for (const QChar ch : name.toLower()) {
        if ((ch >= QLatin1Char('a') && ch <= QLatin1Char('z'))
            || (ch >= QLatin1Char('0') && ch <= QLatin1Char('9'))) {
            slug.append(ch);
            prevDash = false;
        } else if (!slug.isEmpty() && !prevDash) {
            slug.append(QLatin1Char('-'));
            prevDash = true;
        }
    }
    while (slug.endsWith(QLatin1Char('-')))
        slug.chop(1);
    if (slug.isEmpty() || slug == QLatin1String(kPreviousProfileId))
        slug = QStringLiteral("profile");

    QSet<QString> used;
    used.insert(QLatin1String(kPreviousProfileId));
    for (const ProfileInfo &p : list(paths))
        used.insert(p.id);

    if (!used.contains(slug))
        return slug;
    for (int n = 2; ; ++n) {
        const QString candidate = slug + QLatin1Char('-') + QString::number(n);
        if (!used.contains(candidate))
            return candidate;
    }
}

bool saveCurrent(const QString &id, const SaveOptions &opts, QString *error, const Paths &paths)
{
    if (!isValidProfileId(id)) {
        if (error)
            *error = QObject::tr("Invalid profile ID.");
        return false;
    }
    if (!opts.isPrevious && id == QLatin1String(kPreviousProfileId)) {
        if (error)
            *error = QObject::tr("Reserved profile ID.");
        return false;
    }
    if (QFileInfo::exists(QDir(paths.systemProfilesDir).filePath(id + QStringLiteral("/profile.conf")))) {
        if (error)
            *error = QObject::tr("Built-in profiles cannot be overwritten.");
        return false;
    }

    const QString name = opts.name.trimmed();
    if (name.isEmpty()) {
        if (error)
            *error = QObject::tr("Preset name cannot be empty.");
        return false;
    }
    const bool anyIncluded = opts.includePanels || opts.includeTheme || opts.includeAccent
        || opts.includeIconTheme || opts.includeUiSize || opts.includeFonts || opts.includeWallpaper;
    if (!anyIncluded) {
        if (error)
            *error = QObject::tr("Select at least one category to include in the preset.");
        return false;
    }

    if (!QDir().mkpath(paths.userProfilesDir)) {
        if (error)
            *error = QObject::tr("Could not create profiles directory.");
        return false;
    }

    const QString stagingDir = QDir(paths.userProfilesDir).filePath(
        QStringLiteral(".") + id + QStringLiteral(".tmp.") + QUuid::createUuid().toString(QUuid::Id128));
    if (!QDir().mkpath(stagingDir)) {
        if (error)
            *error = QObject::tr("Could not create staging directory.");
        return false;
    }

    auto cleanupStaging = [&] { QDir(stagingDir).removeRecursively(); };

    // 1. profile.conf (metadata + explicit Forest.conf keys)
    {
        QSettings liveForest(configFile(paths.configDir, QStringLiteral("Forest.conf")), QSettings::IniFormat);
        QSettings profileConf(configFile(stagingDir, QStringLiteral("profile.conf")), QSettings::IniFormat);

        profileConf.beginGroup(QLatin1String(kProfileGroup));
        profileConf.setValue(QStringLiteral("name"), name);
        if (!opts.description.trimmed().isEmpty())
            profileConf.setValue(QStringLiteral("description"), opts.description.trimmed());
        profileConf.setValue(QStringLiteral("version"), paths.currentVersion);
        profileConf.setValue(QStringLiteral("snapshot"), true);
        profileConf.setValue(QStringLiteral("includes_fonts"), opts.includeFonts);
        profileConf.setValue(QStringLiteral("includes_wallpaper"), opts.includeWallpaper);
        if (opts.isPrevious && !opts.previousActiveId.isEmpty())
            profileConf.setValue(QStringLiteral("previous_active"), opts.previousActiveId);
        profileConf.endGroup();

        const QString theme = liveForest.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
        const QColor accent = effectiveAccent(paths.themesDir, theme,
                                              liveForest.value(QStringLiteral("accent_color")).toString());
        const QString iconTheme = liveForest.value(QStringLiteral("icon_theme"),
                                                   foresttheme::defaultIconTheme()).toString();
        const int uiSize = foresttheme::readUiSizePercent(
            liveForest, QLatin1String(foresttheme::kUiSizeKey)).value_or(foresttheme::kDefaultUiSize);
        const std::optional<int> uiTextSize = foresttheme::readUiSizePercent(
            liveForest, QLatin1String(foresttheme::kUiTextSizeKey));

        if (opts.includeTheme)
            profileConf.setValue(QStringLiteral("theme"), theme);
        if (opts.includeAccent)
            profileConf.setValue(QStringLiteral("accent_color"), accent.isValid() ? accent.name(QColor::HexRgb) : QString());
        if (opts.includeIconTheme)
            profileConf.setValue(QStringLiteral("icon_theme"), iconTheme);
        if (opts.includeUiSize) {
            profileConf.setValue(QLatin1String(foresttheme::kUiSizeKey), uiSize);
            profileConf.setValue(QLatin1String(foresttheme::kUiTextSizeKey),
                                 uiTextSize ? QVariant(*uiTextSize) : QVariant(QString()));
        }

        if (opts.includeFonts) {
            foresttheme::writeSystemFont(profileConf, foresttheme::readSystemFont(liveForest));
            foresttheme::writeFixedFont(profileConf, foresttheme::readFixedFont(liveForest));
        }

        if (opts.includeWallpaper) {
            liveForest.beginGroup(QLatin1String(desktopconfig::group));
            const wallpaper::Config wp = desktopconfig::readWallpaper(liveForest);
            liveForest.endGroup();

            profileConf.beginGroup(QLatin1String(desktopconfig::group));
            desktopconfig::writeWallpaper(profileConf, wp);
            profileConf.endGroup();
        }

        profileConf.sync();
        if (profileConf.status() != QSettings::NoError) {
            cleanupStaging();
            if (error)
                *error = QObject::tr("Could not write profile.conf.");
            return false;
        }
    }

    if (opts.includePanels) {
        // 2. Main Menu.conf (menuicon only)
        {
            QSettings liveMenu(configFile(paths.configDir, QStringLiteral("Main Menu.conf")), QSettings::IniFormat);
            QSettings dstMenu(configFile(stagingDir, QStringLiteral("Main Menu.conf")), QSettings::IniFormat);
            const QString icon = liveMenu.value(QStringLiteral("menuicon")).toString().trimmed();
            dstMenu.setValue(QStringLiteral("menuicon"), icon);
            dstMenu.sync();
        }

        // 3. Taskbar.conf ([General] behaviour only; never [pins])
        {
            QSettings liveTaskbar(configFile(paths.configDir, QStringLiteral("Taskbar.conf")), QSettings::IniFormat);
            QSettings dstTaskbar(configFile(stagingDir, QStringLiteral("Taskbar.conf")), QSettings::IniFormat);
            for (const QString &key : taskbarGeneralKeys())
                dstTaskbar.setValue(key, liveTaskbar.value(key, taskbarDefaultValue(key)));
            dstTaskbar.sync();
        }

        // 4. Panel.conf + panel/<id>.conf (excluding quicklaunch launchers)
        {
            QSettings livePanel(configFile(paths.configDir, QStringLiteral("Panel.conf")), QSettings::IniFormat);
            const QList<PanelSnapshot> panels = readPanelSnapshots(livePanel);

            QSettings dstPanel(configFile(stagingDir, QStringLiteral("Panel.conf")), QSettings::IniFormat);
            writePanelSnapshots(dstPanel, panels);

            for (const PanelSnapshot &panel : panels) {
                for (const panelconfig::PluginEntry &applet : panel.applets) {
                    if (panelconfig::isBuiltIn(applet.name) || applet.name == QLatin1String("quicklaunch"))
                        continue;
                    const QString src = instanceConfPath(paths.configDir, applet.id);
                    if (!QFileInfo::exists(src))
                        continue;
                    if (!copyFileOverwrite(src, instanceConfPath(stagingDir, applet.id))) {
                        cleanupStaging();
                        if (error)
                            *error = QObject::tr("Could not save settings for %1.").arg(applet.id);
                        return false;
                    }
                }
            }
        }
    }

    const QString targetDir = QDir(paths.userProfilesDir).filePath(id);
    if (!atomicSwapDirectory(stagingDir, targetDir, error)) {
        cleanupStaging();
        return false;
    }
    return true;
}

bool updateProfile(const QString &id, QString *error, const Paths &paths)
{
    const auto info = find(id, paths);
    if (!info) {
        if (error)
            *error = QObject::tr("Profile not found.");
        return false;
    }
    if (info->builtin || info->isPrevious) {
        if (error)
            *error = QObject::tr("This profile cannot be updated.");
        return false;
    }

    SaveOptions opts;
    opts.name = info->name;
    opts.description = info->description;
    opts.includePanels = info->includesPanels;
    opts.includeTheme = info->includesTheme;
    opts.includeAccent = info->includesAccent;
    opts.includeIconTheme = info->includesIconTheme;
    opts.includeUiSize = info->includesUiSize;
    opts.includeFonts = info->includesFonts;
    opts.includeWallpaper = info->includesWallpaper;
    return saveCurrent(id, opts, error, paths);
}

bool renameProfile(const QString &id, const QString &newName, const QString &newDescription,
                   QString *error, const Paths &paths)
{
    const auto info = find(id, paths);
    if (!info) {
        if (error)
            *error = QObject::tr("Profile not found.");
        return false;
    }
    if (info->builtin || info->isPrevious) {
        if (error)
            *error = QObject::tr("This profile cannot be renamed.");
        return false;
    }
    const QString trimmedName = newName.trimmed();
    if (trimmedName.isEmpty()) {
        if (error)
            *error = QObject::tr("Profile name cannot be empty.");
        return false;
    }

    QSettings conf(configFile(info->dirPath, QStringLiteral("profile.conf")), QSettings::IniFormat);
    conf.beginGroup(QLatin1String(kProfileGroup));
    conf.setValue(QStringLiteral("name"), trimmedName);
    if (newDescription.trimmed().isEmpty())
        conf.remove(QStringLiteral("description"));
    else
        conf.setValue(QStringLiteral("description"), newDescription.trimmed());
    conf.endGroup();
    conf.sync();
    if (conf.status() != QSettings::NoError) {
        if (error)
            *error = QObject::tr("Could not save profile metadata.");
        return false;
    }
    return true;
}

bool deleteProfile(const QString &id, QString *error, const Paths &paths)
{
    const auto info = find(id, paths);
    if (!info) {
        if (error)
            *error = QObject::tr("Profile not found.");
        return false;
    }
    if (info->builtin) {
        if (error)
            *error = QObject::tr("Built-in profiles cannot be deleted.");
        return false;
    }
    if (!QDir(info->dirPath).removeRecursively()) {
        if (error)
            *error = QObject::tr("Could not delete profile directory.");
        return false;
    }
    if (activeProfileId(paths) == id)
        setActiveProfileId(QString(), paths);
    return true;
}

bool isModified(const QString &id, const Paths &paths)
{
    const auto info = find(id, paths);
    if (!info)
        return false;

    const auto prep = prepareProfile(*info, paths);
    if (!prep)
        return true;

    const QString workDir = prep->tempDir->path();
    QSettings profForest(prep->forestConfPath, QSettings::IniFormat);
    QSettings liveForest(configFile(paths.configDir, QStringLiteral("Forest.conf")), QSettings::IniFormat);

    const QString liveTheme = liveForest.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
    if (profForest.contains(QStringLiteral("theme")) && prep->missingTheme.isEmpty()) {
        const QString profTheme = profForest.value(QStringLiteral("theme")).toString().trimmed();
        if (!profTheme.isEmpty() && profTheme != liveTheme)
            return true;
    }
    if (profForest.contains(QStringLiteral("accent_color"))) {
        const QString compareTheme = prep->missingTheme.isEmpty() && !profForest.value(QStringLiteral("theme")).toString().trimmed().isEmpty()
            ? profForest.value(QStringLiteral("theme")).toString().trimmed()
            : liveTheme;
        const QColor profAccent = effectiveAccent(paths.themesDir, compareTheme,
                                                  profForest.value(QStringLiteral("accent_color")).toString());
        const QColor liveAccent = effectiveAccent(paths.themesDir, liveTheme,
                                                  liveForest.value(QStringLiteral("accent_color")).toString());
        if (profAccent != liveAccent)
            return true;
    }
    if (profForest.contains(QStringLiteral("icon_theme"))) {
        const QString profIcon = profForest.value(QStringLiteral("icon_theme")).toString().trimmed();
        const QString liveIcon = liveForest.value(QStringLiteral("icon_theme"), foresttheme::defaultIconTheme()).toString();
        if (!profIcon.isEmpty() && profIcon != liveIcon)
            return true;
    }
    if (profForest.contains(QLatin1String(foresttheme::kUiSizeKey))) {
        const int profUi = foresttheme::readUiSizePercent(
            profForest, QLatin1String(foresttheme::kUiSizeKey)).value_or(foresttheme::kDefaultUiSize);
        const int liveUi = foresttheme::readUiSizePercent(
            liveForest, QLatin1String(foresttheme::kUiSizeKey)).value_or(foresttheme::kDefaultUiSize);
        if (profUi != liveUi)
            return true;
    }
    if (profForest.contains(QLatin1String(foresttheme::kUiTextSizeKey))) {
        const std::optional<int> profText = foresttheme::readUiSizePercent(
            profForest, QLatin1String(foresttheme::kUiTextSizeKey));
        const std::optional<int> liveText = foresttheme::readUiSizePercent(
            liveForest, QLatin1String(foresttheme::kUiTextSizeKey));
        if (profText != liveText)
            return true;
    }
    if (prep->info.includesFonts) {
        if (foresttheme::readSystemFont(profForest) != foresttheme::readSystemFont(liveForest)
            || foresttheme::readFixedFont(profForest) != foresttheme::readFixedFont(liveForest)) {
            return true;
        }
    }
    if (prep->info.includesWallpaper) {
        profForest.beginGroup(QLatin1String(desktopconfig::group));
        const wallpaper::Config profWp = desktopconfig::readWallpaper(profForest);
        profForest.endGroup();

        liveForest.beginGroup(QLatin1String(desktopconfig::group));
        const wallpaper::Config liveWp = desktopconfig::readWallpaper(liveForest);
        liveForest.endGroup();

        if (profWp != liveWp)
            return true;
    }

    const QString profMenuPath = configFile(workDir, QStringLiteral("Main Menu.conf"));
    if (QFileInfo::exists(profMenuPath)) {
        QSettings profMenu(profMenuPath, QSettings::IniFormat);
        if (profMenu.contains(QStringLiteral("menuicon"))) {
            QSettings liveMenu(configFile(paths.configDir, QStringLiteral("Main Menu.conf")), QSettings::IniFormat);
            auto normIcon = [](const QString &v) {
                const QString t = v.trimmed();
                return t.isEmpty() ? QLatin1String(kDefaultMenuIcon) : t;
            };
            if (normIcon(profMenu.value(QStringLiteral("menuicon")).toString())
                != normIcon(liveMenu.value(QStringLiteral("menuicon")).toString())) {
                return true;
            }
        }
    }

    const QString profTaskbarPath = configFile(workDir, QStringLiteral("Taskbar.conf"));
    if (QFileInfo::exists(profTaskbarPath)) {
        QSettings profTaskbar(profTaskbarPath, QSettings::IniFormat);
        QSettings liveTaskbar(configFile(paths.configDir, QStringLiteral("Taskbar.conf")), QSettings::IniFormat);
        for (const QString &key : taskbarGeneralKeys()) {
            if (!profTaskbar.contains(key))
                continue;
            const QVariant def = taskbarDefaultValue(key);
            if (canonicalVariant(profTaskbar.value(key, def)) != canonicalVariant(liveTaskbar.value(key, def)))
                return true;
        }
    }

    if (prep->hasPanelConf) {
        QSettings livePanel(configFile(paths.configDir, QStringLiteral("Panel.conf")), QSettings::IniFormat);
        const QList<PanelSnapshot> livePanels = readPanelSnapshots(livePanel);
        if (livePanels != prep->panels)
            return true;

        for (const PanelSnapshot &panel : prep->panels) {
            for (const panelconfig::PluginEntry &applet : panel.applets) {
                if (panelconfig::isBuiltIn(applet.name) || applet.name == QLatin1String("quicklaunch"))
                    continue;
                const QString profInst = instanceConfPath(workDir, applet.id);
                const QString liveInst = instanceConfPath(paths.configDir, applet.id);
                if (QFileInfo::exists(profInst)) {
                    if (readFlatSettingsMap(profInst) != readFlatSettingsMap(liveInst))
                        return true;
                } else if (prep->info.isSnapshot) {
                    if (!readFlatSettingsMap(liveInst).isEmpty())
                        return true;
                }
            }
        }
    }

    return false;
}

ApplyResult applyFiles(const QString &id, bool savePrevious, const Paths &paths)
{
    ApplyResult result;
    const auto info = find(id, paths);
    if (!info) {
        result.error = QObject::tr("Profile not found.");
        return result;
    }

    // Copy and upgrade the target BEFORE saving "previous" so applying "previous" never clobbers itself.
    QString prepError;
    const auto prep = prepareProfile(*info, paths, &prepError);
    if (!prep) {
        result.error = prepError;
        return result;
    }

    const QString previousActiveBeforeSwitch = activeProfileId(paths);

    // Step 1: Save current setup as "Previous setup" (always capturing every preset category so Undo restores all).
    if (savePrevious) {
        SaveOptions prevOpts;
        prevOpts.name = QObject::tr("Previous setup");
        prevOpts.includePanels = true;
        prevOpts.includeTheme = true;
        prevOpts.includeAccent = true;
        prevOpts.includeIconTheme = true;
        prevOpts.includeUiSize = true;
        prevOpts.includeFonts = true;
        prevOpts.includeWallpaper = true;
        prevOpts.isPrevious = true;
        prevOpts.previousActiveId = previousActiveBeforeSwitch;
        QString prevErr;
        if (!saveCurrent(QLatin1String(kPreviousProfileId), prevOpts, &prevErr, paths)) {
            result.error = QObject::tr("Could not back up current setup: %1").arg(prevErr);
            return result;
        }
    }

    result.missingApplets = prep->missingApplets;
    result.missingTheme = prep->missingTheme;
    if (!prep->missingTheme.isEmpty()) {
        result.warnings.append(
            QObject::tr("Theme \"%1\" is not installed; kept the current theme.").arg(prep->missingTheme));
    }
    if (!prep->missingApplets.isEmpty()) {
        result.warnings.append(
            QObject::tr("Skipped unavailable panel applets: %1").arg(prep->missingApplets.join(QStringLiteral(", "))));
    }

    QDir().mkpath(paths.configDir);
    const QString workDir = prep->tempDir->path();

    // Snapshot live panel applets & instance files before overwriting anything.
    QList<PanelSnapshot> oldPanels;
    QHash<QString, QString> oldAppletTypes; // id -> name
    QList<panelconfig::PluginEntry> oldAllApplets;
    QHash<QString, QByteArray> oldInstanceBytes; // id -> file bytes (for ready-made inheritance)
    {
        QSettings livePanel(configFile(paths.configDir, QStringLiteral("Panel.conf")), QSettings::IniFormat);
        oldPanels = readPanelSnapshots(livePanel);
        for (const PanelSnapshot &p : oldPanels) {
            for (const panelconfig::PluginEntry &a : p.applets) {
                oldAppletTypes.insert(a.id, a.name);
                oldAllApplets.append(a);
                const QString path = instanceConfPath(paths.configDir, a.id);
                QFile f(path);
                if (f.open(QIODevice::ReadOnly))
                    oldInstanceBytes.insert(a.id, f.readAll());
            }
        }
    }

    // Step 3a: Forest.conf (explicit keys only)
    {
        QSettings profForest(prep->forestConfPath, QSettings::IniFormat);
        QSettings liveForest(configFile(paths.configDir, QStringLiteral("Forest.conf")), QSettings::IniFormat);

        const QString oldTheme = liveForest.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
        const QString oldAccent = liveForest.value(QStringLiteral("accent_color")).toString();
        const QString oldIcon = liveForest.value(QStringLiteral("icon_theme"), foresttheme::defaultIconTheme()).toString();
        const foresttheme::UiScale oldScale = foresttheme::readUiScale(liveForest);
        const foresttheme::FontSpec oldSysFont = foresttheme::readSystemFont(liveForest);
        const foresttheme::FontSpec oldFixedFont = foresttheme::readFixedFont(liveForest);
        liveForest.beginGroup(QLatin1String(desktopconfig::group));
        const wallpaper::Config oldWp = desktopconfig::readWallpaper(liveForest);
        liveForest.endGroup();

        if (profForest.contains(QStringLiteral("theme")) && prep->missingTheme.isEmpty()) {
            const QString t = profForest.value(QStringLiteral("theme")).toString().trimmed();
            if (!t.isEmpty())
                liveForest.setValue(QStringLiteral("theme"), t);
        }
        if (profForest.contains(QStringLiteral("accent_color"))) {
            const QString newTheme = liveForest.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
            const QColor accent = effectiveAccent(paths.themesDir, newTheme,
                                                  profForest.value(QStringLiteral("accent_color")).toString());
            if (accent.isValid())
                liveForest.setValue(QStringLiteral("accent_color"), accent.name(QColor::HexRgb));
            else
                liveForest.remove(QStringLiteral("accent_color"));
        }
        if (profForest.contains(QStringLiteral("icon_theme"))) {
            const QString icon = profForest.value(QStringLiteral("icon_theme")).toString().trimmed();
            if (!icon.isEmpty())
                liveForest.setValue(QStringLiteral("icon_theme"), icon);
        }
        if (profForest.contains(QLatin1String(foresttheme::kUiSizeKey))) {
            const int ui = foresttheme::readUiSizePercent(
                profForest, QLatin1String(foresttheme::kUiSizeKey)).value_or(foresttheme::kDefaultUiSize);
            if (ui == foresttheme::kDefaultUiSize)
                liveForest.remove(QLatin1String(foresttheme::kUiSizeKey));
            else
                liveForest.setValue(QLatin1String(foresttheme::kUiSizeKey), ui);
        }
        if (profForest.contains(QLatin1String(foresttheme::kUiTextSizeKey))) {
            const std::optional<int> text = foresttheme::readUiSizePercent(
                profForest, QLatin1String(foresttheme::kUiTextSizeKey));
            if (text)
                liveForest.setValue(QLatin1String(foresttheme::kUiTextSizeKey), *text);
            else
                liveForest.remove(QLatin1String(foresttheme::kUiTextSizeKey));
        }
        if (prep->info.includesFonts) {
            foresttheme::writeSystemFont(liveForest, foresttheme::readSystemFont(profForest));
            foresttheme::writeFixedFont(liveForest, foresttheme::readFixedFont(profForest));
        }
        if (prep->info.includesWallpaper) {
            profForest.beginGroup(QLatin1String(desktopconfig::group));
            const wallpaper::Config wp = desktopconfig::readWallpaper(profForest);
            profForest.endGroup();

            liveForest.beginGroup(QLatin1String(desktopconfig::group));
            desktopconfig::writeWallpaper(liveForest, wp);
            liveForest.endGroup();
        }
        liveForest.sync();

        const QString newTheme = liveForest.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
        const QString newAccent = liveForest.value(QStringLiteral("accent_color")).toString();
        const QString newIcon = liveForest.value(QStringLiteral("icon_theme"), foresttheme::defaultIconTheme()).toString();
        const foresttheme::UiScale newScale = foresttheme::readUiScale(liveForest);
        const foresttheme::FontSpec newSysFont = foresttheme::readSystemFont(liveForest);
        const foresttheme::FontSpec newFixedFont = foresttheme::readFixedFont(liveForest);
        liveForest.beginGroup(QLatin1String(desktopconfig::group));
        const wallpaper::Config newWp = desktopconfig::readWallpaper(liveForest);
        liveForest.endGroup();

        result.themeOrScaleChanged = (newTheme != oldTheme || newAccent != oldAccent || newScale != oldScale);
        result.iconThemeChanged = (newIcon != oldIcon);
        result.fontsChanged = (newSysFont != oldSysFont || newFixedFont != oldFixedFont);
        result.wallpaperChanged = (newWp != oldWp);
    }

    // Step 3b: Main Menu.conf (menuicon)
    const QString profMenuPath = configFile(workDir, QStringLiteral("Main Menu.conf"));
    if (QFileInfo::exists(profMenuPath)) {
        QSettings profMenu(profMenuPath, QSettings::IniFormat);
        if (profMenu.contains(QStringLiteral("menuicon"))) {
            QSettings liveMenu(configFile(paths.configDir, QStringLiteral("Main Menu.conf")), QSettings::IniFormat);
            const QString icon = profMenu.value(QStringLiteral("menuicon")).toString().trimmed();
            if (icon.isEmpty() || icon == QLatin1String(kDefaultMenuIcon))
                liveMenu.remove(QStringLiteral("menuicon"));
            else
                liveMenu.setValue(QStringLiteral("menuicon"), icon);
            liveMenu.sync();
        }
    }

    // Step 3c: Taskbar.conf ([General] behaviour only; [pins] left untouched)
    const QString profTaskbarPath = configFile(workDir, QStringLiteral("Taskbar.conf"));
    if (QFileInfo::exists(profTaskbarPath)) {
        QSettings profTaskbar(profTaskbarPath, QSettings::IniFormat);
        QSettings liveTaskbar(configFile(paths.configDir, QStringLiteral("Taskbar.conf")), QSettings::IniFormat);
        for (const QString &key : taskbarGeneralKeys()) {
            if (profTaskbar.contains(key))
                liveTaskbar.setValue(key, profTaskbar.value(key));
        }
        liveTaskbar.sync();
    }

    // Step 3d & 3e: panel/<id>.conf (plus quicklaunch carryover) and Panel.conf LAST.
    if (prep->hasPanelConf) {
        result.panelsChanged = true;

        QSet<QString> liveQuicklaunchIds;
        QStringList liveQuicklaunchOrder;
        for (const panelconfig::PluginEntry &a : oldAllApplets) {
            if (a.name == QLatin1String("quicklaunch")) {
                liveQuicklaunchIds.insert(a.id);
                liveQuicklaunchOrder.append(a.id);
            }
        }

        // Collect all existing quicklaunch launcher files (live first, then preserved on disk).
        QHash<QString, QStringList> existingQuicklaunchers;
        QStringList quicklaunchSources;
        auto inspectQuicklaunch = [&](const QString &qlId) {
            if (existingQuicklaunchers.contains(qlId))
                return;
            const QString file = instanceConfPath(paths.configDir, qlId);
            if (!QFileInfo::exists(file))
                return;
            QSettings s(file, QSettings::IniFormat);
            const QStringList launchers = quicklaunchconfig::readLaunchers(s);
            existingQuicklaunchers.insert(qlId, launchers);
            if (!launchers.isEmpty())
                quicklaunchSources.append(qlId);
        };
        for (const QString &qlId : liveQuicklaunchOrder)
            inspectQuicklaunch(qlId);

        const QDir livePanelDir(QDir(paths.configDir).filePath(QStringLiteral("panel")));
        if (livePanelDir.exists()) {
            for (const QString &fileName : livePanelDir.entryList({QStringLiteral("*.conf")}, QDir::Files, QDir::Name)) {
                const QString baseId = QFileInfo(fileName).completeBaseName();
                if (isQuicklaunchFile(livePanelDir.filePath(fileName), baseId, liveQuicklaunchIds))
                    inspectQuicklaunch(baseId);
            }
        }

        QList<panelconfig::PluginEntry> newAllApplets;
        QSet<QString> newAppletIds;
        QStringList newQuicklaunchIds;
        for (const PanelSnapshot &p : prep->panels) {
            for (const panelconfig::PluginEntry &a : p.applets) {
                newAllApplets.append(a);
                newAppletIds.insert(a.id);
                if (a.name == QLatin1String("quicklaunch"))
                    newQuicklaunchIds.append(a.id);
            }
        }

        // Carry over quicklaunch launchers without ever losing files if the new profile has fewer/none.
        QSet<QString> consumedQuicklaunchSources;
        QSet<QString> movedQuicklaunchSources;
        QStringList unmatchedNewQl;
        for (const QString &newQlId : newQuicklaunchIds) {
            const bool exactLiveMatch = liveQuicklaunchIds.contains(newQlId)
                && existingQuicklaunchers.contains(newQlId);
            const bool exactPreservedMatch = liveQuicklaunchIds.isEmpty()
                && !existingQuicklaunchers.value(newQlId).isEmpty();
            if (exactLiveMatch || exactPreservedMatch) {
                consumedQuicklaunchSources.insert(newQlId);
            } else {
                unmatchedNewQl.append(newQlId);
            }
        }
        for (const QString &newQlId : unmatchedNewQl) {
            QString sourceId;
            for (const QString &cand : quicklaunchSources) {
                if (!consumedQuicklaunchSources.contains(cand)) {
                    sourceId = cand;
                    break;
                }
            }
            if (sourceId.isEmpty())
                continue;
            consumedQuicklaunchSources.insert(sourceId);
            if (sourceId != newQlId) {
                QDir().mkpath(livePanelDir.absolutePath());
                QSettings dst(instanceConfPath(paths.configDir, newQlId), QSettings::IniFormat);
                quicklaunchconfig::writeLaunchers(dst, existingQuicklaunchers.value(sourceId));
                dst.sync();
                movedQuicklaunchSources.insert(sourceId);
            }
        }

        // Per-instance settings for non-quicklaunch applets.
        QHash<QString, int> typeOccurrence;
        for (const panelconfig::PluginEntry &a : newAllApplets) {
            if (panelconfig::isBuiltIn(a.name) || a.name == QLatin1String("quicklaunch"))
                continue;
            const int occ = typeOccurrence[a.name]++;
            const QString profInst = instanceConfPath(workDir, a.id);
            const QString liveInst = instanceConfPath(paths.configDir, a.id);

            if (QFileInfo::exists(profInst)) {
                copyFileOverwrite(profInst, liveInst);
            } else if (!prep->info.isSnapshot) {
                // Ready-made profile: keep the user's settings for the same type of applet.
                QString inheritFrom;
                if (oldAppletTypes.value(a.id) == a.name && oldInstanceBytes.contains(a.id)) {
                    inheritFrom = a.id;
                } else {
                    int seen = 0;
                    QString firstMatch;
                    for (const panelconfig::PluginEntry &oldA : oldAllApplets) {
                        if (oldA.name != a.name || !oldInstanceBytes.contains(oldA.id))
                            continue;
                        if (firstMatch.isEmpty())
                            firstMatch = oldA.id;
                        if (seen == occ) {
                            inheritFrom = oldA.id;
                            break;
                        }
                        ++seen;
                    }
                    if (inheritFrom.isEmpty())
                        inheritFrom = firstMatch;
                }
                if (!inheritFrom.isEmpty()) {
                    QDir().mkpath(QFileInfo(liveInst).absolutePath());
                    QSaveFile out(liveInst);
                    if (out.open(QIODevice::WriteOnly)) {
                        out.write(oldInstanceBytes.value(inheritFrom));
                        out.commit();
                    }
                }
            } else {
                // Saved snapshot had default settings (no instance file) for this applet.
                QFile::remove(liveInst);
            }
        }

        // Write Panel.conf LAST.
        QSettings livePanel(configFile(paths.configDir, QStringLiteral("Panel.conf")), QSettings::IniFormat);
        writePanelSnapshots(livePanel, prep->panels);

        // Kept applet IDs need reloadapplet(id) after PanelHost::reload().
        for (const panelconfig::PluginEntry &a : newAllApplets) {
            if (panelconfig::isBuiltIn(a.name))
                continue;
            if (oldAppletTypes.value(a.id) == a.name)
                result.keptAppletIds.append(a.id);
        }

        // Unused instance files to remove AFTER PanelHost::reload() returns.
        if (livePanelDir.exists()) {
            for (const QString &fileName : livePanelDir.entryList({QStringLiteral("*.conf")}, QDir::Files, QDir::Name)) {
                const QString baseId = QFileInfo(fileName).completeBaseName();
                if (newAppletIds.contains(baseId))
                    continue;
                const QString fullPath = livePanelDir.filePath(fileName);
                // Preserve quicklaunch files unless their launchers were moved to another quicklaunch ID.
                if (isQuicklaunchFile(fullPath, baseId, liveQuicklaunchIds)
                    && !movedQuicklaunchSources.contains(baseId)) {
                    continue;
                }
                result.unusedInstanceFiles.append(fullPath);
            }
        }
    } else {
        // Panel.conf unchanged, but Main Menu or Taskbar behaviour may have changed for live applets.
        for (const panelconfig::PluginEntry &a : oldAllApplets) {
            if ((a.name == QLatin1String("mainmenu") && QFileInfo::exists(profMenuPath))
                || (a.name == QLatin1String("taskbar") && QFileInfo::exists(profTaskbarPath))) {
                result.keptAppletIds.append(a.id);
            }
        }
    }

    // Update active profile tracker.
    if (info->isPrevious) {
        if (!prep->previousActiveId.isEmpty() && find(prep->previousActiveId, paths))
            setActiveProfileId(prep->previousActiveId, paths);
        else
            setActiveProfileId(QString(), paths);
    } else {
        setActiveProfileId(info->id, paths);
    }

    result.ok = true;
    result.appliedId = info->id;
    result.appliedName = info->name;
    return result;
}

void executeReload(const ApplyResult &result, QObject *context, std::function<void()> onFinished)
{
    if (!result.ok)
        return;

    const bool hasContext = (context != nullptr);
    QPointer<QObject> guard(context);
    auto finish = [result, hasContext, guard, onFinished = std::move(onFinished)]() mutable {
        for (const QString &appletId : result.keptAppletIds)
            forestbus::callAsync(forestbus::panel, QStringLiteral("reloadapplet"), {appletId});

        for (const QString &file : result.unusedInstanceFiles)
            QFile::remove(file);

        themeapply::Options opts;
        opts.syncThemeAndAccent = result.themeOrScaleChanged;
        opts.syncUiSize = result.themeOrScaleChanged;
        opts.syncIconTheme = result.iconThemeChanged;
        opts.syncFonts = result.fontsChanged;
        opts.reloadWallpaper = result.wallpaperChanged;
        opts.reloadShellStylesheet = result.themeOrScaleChanged || result.fontsChanged;
        opts.applySelf = result.themeOrScaleChanged || result.fontsChanged;
        themeapply::applyAppearance(opts);

        if (onFinished && (!hasContext || !guard.isNull()))
            onFinished();
    };

    // Wait for PanelHost::reload() before calling reloadapplet and deleting unused instance files.
    if (result.panelsChanged) {
        const QDBusPendingCall call = forestbus::callAsync(forestbus::panel, QStringLiteral("reload"));
        if (call.isFinished()) {
            finish();
            return;
        }
        auto *watcher = new QDBusPendingCallWatcher(call, qApp);
        QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher,
                         [watcher, finish = std::move(finish)]() mutable {
            finish();
            watcher->deleteLater();
        });
        return;
    }

    finish();
}

} // namespace desktopprofiles
