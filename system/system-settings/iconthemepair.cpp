// SPDX-License-Identifier: LGPL-3.0-or-later

#include "iconthemepair.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTextStream>

namespace iconthemepair {

namespace {

bool isEligible(const QHash<QString, ThemeInfo> &installed, const QString &id)
{
    auto it = installed.constFind(id);
    return it != installed.constEnd() && !it->hidden && it->hasDirectories;
}

// Parses index.theme line-by-line so commas in Name/Comment aren't split by QSettings.
void parseIndexTheme(const QString &indexPath, ThemeInfo &info)
{
    QFile f(indexPath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return;

    QString section;
    QTextStream ts(&f);
    while (!ts.atEnd()) {
        const QString line = ts.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        if (line.startsWith(QLatin1Char('[')) && line.endsWith(QLatin1Char(']'))) {
            section = line.mid(1, line.size() - 2);
            continue;
        }
        if (section != QLatin1String("Icon Theme"))
            continue;
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString key = line.left(eq).trimmed();
        const QString val = line.mid(eq + 1).trimmed();

        if (key == QLatin1String("Hidden")) {
            info.hidden = (val.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
        } else if (key == QLatin1String("Directories")) {
            for (const QString &dir : val.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
                if (!dir.trimmed().isEmpty()) {
                    info.hasDirectories = true;
                    break;
                }
            }
        } else if (key == QLatin1String("FollowsColorScheme")) {
            info.followsColorScheme = (val.compare(QLatin1String("true"), Qt::CaseInsensitive) == 0);
        }
    }
}

struct ParsedName {
    QString base;
    QChar separator = QLatin1Char('-');
    bool hasSuffix = false;
};

ParsedName parseThemeName(const QString &name)
{
    static constexpr const char *kSuffixes[] = {
        "-dark", "_dark", " dark",
        "-light", "_light", " light",
    };
    for (const char *raw : kSuffixes) {
        const QLatin1String suffix(raw);
        if (name.size() > suffix.size() && name.endsWith(suffix, Qt::CaseInsensitive)) {
            const QString stem = name.left(name.size() - suffix.size());
            if (!stem.isEmpty())
                return {stem, QLatin1Char(raw[0]), true};
        }
    }
    return {name, QLatin1Char('-'), false};
}

bool prefersTitleCase(const QString &base)
{
    for (const QChar ch : base) {
        if (ch.isLetter())
            return ch.isUpper();
    }
    return true;
}

QString findInstalledId(const QHash<QString, ThemeInfo> &installed, const QString &candidate)
{
    if (isEligible(installed, candidate))
        return candidate;
    for (auto it = installed.constBegin(); it != installed.constEnd(); ++it) {
        if (!it->hidden && it->hasDirectories
            && it.key().compare(candidate, Qt::CaseInsensitive) == 0) {
            return it.key();
        }
    }
    return {};
}

QString findVariant(const QHash<QString, ThemeInfo> &installed,
                    const QString &base, QChar preferredSep, bool dark)
{
    QList<QChar> seps = {preferredSep, QLatin1Char('-'), QLatin1Char('_'), QLatin1Char(' ')};
    QList<QChar> uniqueSeps;
    for (QChar sep : seps) {
        if (!uniqueSeps.contains(sep))
            uniqueSeps.append(sep);
    }

    const QStringList words = prefersTitleCase(base)
        ? (dark ? QStringList{QStringLiteral("Dark"), QStringLiteral("dark")}
                : QStringList{QStringLiteral("Light"), QStringLiteral("light")})
        : (dark ? QStringList{QStringLiteral("dark"), QStringLiteral("Dark")}
                : QStringList{QStringLiteral("light"), QStringLiteral("Light")});

    // Prefer exact-case matches across separators before case-insensitive fallback.
    for (QChar sep : uniqueSeps) {
        for (const QString &word : words) {
            const QString candidate = base + sep + word;
            if (isEligible(installed, candidate))
                return candidate;
        }
    }
    for (QChar sep : uniqueSeps) {
        const QString found = findInstalledId(installed, base + sep + words.first());
        if (!found.isEmpty())
            return found;
    }
    return {};
}

} // namespace

QStringList defaultSearchRoots()
{
    QStringList dirs = {QDir::home().filePath(QStringLiteral(".icons"))};
    for (const QString &path : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
        dirs.append(QDir(path).filePath(QStringLiteral("icons")));
    dirs.removeDuplicates();
    return dirs;
}

QHash<QString, ThemeInfo> discoverThemes(const QStringList &searchRoots)
{
    QHash<QString, ThemeInfo> result;
    for (const QString &root : searchRoots) {
        QDir dir(root);
        for (const QString &entry : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString indexPath = dir.filePath(entry + QStringLiteral("/index.theme"));
            if (!QFileInfo::exists(indexPath) || result.contains(entry))
                continue;
            ThemeInfo info;
            info.id = entry;
            parseIndexTheme(indexPath, info);
            result.insert(entry, info);
        }
    }
    return result;
}

QString resolveVariant(const QString &currentTheme, bool dark,
                       const QHash<QString, ThemeInfo> &installed)
{
    const QString trimmed = currentTheme.trimmed();
    if (trimmed.isEmpty())
        return currentTheme;

    const ParsedName parsed = parseThemeName(trimmed);
    const QString darkId = findVariant(installed, parsed.base, parsed.separator, true);
    const QString lightId = findVariant(installed, parsed.base, parsed.separator, false);
    const QString baseId = findInstalledId(installed, parsed.base);

    if (dark) {
        if (!darkId.isEmpty())
            return darkId;
        if (!lightId.isEmpty() && !baseId.isEmpty())
            return baseId;
        return currentTheme;
    }

    if (!lightId.isEmpty())
        return lightId;
    if (!darkId.isEmpty() && !baseId.isEmpty())
        return baseId;
    return currentTheme;
}

PairInfo describePair(const QString &currentTheme,
                      const QHash<QString, ThemeInfo> &installed)
{
    return {
        resolveVariant(currentTheme, false, installed),
        resolveVariant(currentTheme, true, installed),
    };
}

} // namespace iconthemepair
