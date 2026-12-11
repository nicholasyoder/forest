// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "system/system-settings/iconthemepair.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTextStream>

namespace {

void writeIndex(const QString &root, const QString &id, const char *body)
{
    const QString path = root + QLatin1Char('/') + id + QStringLiteral("/index.theme");
    EXPECT(QDir().mkpath(QFileInfo(path).absolutePath()), "mkpath for icon theme fixture");
    QFile f(path);
    EXPECT(f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text), "open index.theme");
    QTextStream(&f) << body;
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);

    QTemporaryDir tempRoot;
    EXPECT(tempRoot.isValid(), "temp dir created");
    const QString userRoot = tempRoot.path() + QStringLiteral("/user-icons");
    const QString sysRoot = tempRoot.path() + QStringLiteral("/sys-icons");

    // 3-way family (like Papirus): base + -Dark + -Light, all FollowsColorScheme=true.
    writeIndex(sysRoot, QStringLiteral("Papirus"),
               "[Icon Theme]\nName=Papirus\nFollowsColorScheme=true\nDirectories=16x16/actions,24x24/panel\n");
    writeIndex(sysRoot, QStringLiteral("Papirus-Dark"),
               "[Icon Theme]\nName=Papirus-Dark\nFollowsColorScheme=true\nDirectories=16x16/actions\n");
    writeIndex(sysRoot, QStringLiteral("Papirus-Light"),
               "[Icon Theme]\nName=Papirus-Light\nFollowsColorScheme=true\nDirectories=24x24/panel\n");

    // 2-way dark-only family (like breeze) + cursor-only Breeze_Light without Directories=.
    writeIndex(sysRoot, QStringLiteral("breeze"),
               "[Icon Theme]\nName=Breeze\nFollowsColorScheme=true\nDirectories=actions/16\n");
    writeIndex(sysRoot, QStringLiteral("breeze-dark"),
               "[Icon Theme]\nName=Breeze Dark\nFollowsColorScheme=true\nDirectories=actions/16\n");
    writeIndex(sysRoot, QStringLiteral("Breeze_Light"),
               "[Icon Theme]\nName=Breeze Light\nComment=Cursor theme only\n");

    // 2-way light-only family (base + -Light, no -Dark).
    writeIndex(sysRoot, QStringLiteral("Numix"),
               "[Icon Theme]\nName=Numix\nDirectories=16/actions\n");
    writeIndex(sysRoot, QStringLiteral("Numix-Light"),
               "[Icon Theme]\nName=Numix Light\nDirectories=16/actions\n");

    // 2-way suffix-only family (no bare base).
    writeIndex(sysRoot, QStringLiteral("Fluent-purple-dark"),
               "[Icon Theme]\nName=Fluent Purple Dark\nDirectories=scalable/apps\n");
    writeIndex(sysRoot, QStringLiteral("Fluent-purple-light"),
               "[Icon Theme]\nName=Fluent Purple Light\nDirectories=scalable/apps\n");

    // Underscore separator family.
    writeIndex(sysRoot, QStringLiteral("My_Icons"),
               "[Icon Theme]\nName=My Icons\nDirectories=scalable/apps\n");
    writeIndex(sysRoot, QStringLiteral("My_Icons_dark"),
               "[Icon Theme]\nName=My Icons Dark\nDirectories=scalable/apps\n");

    // Single theme with no variants and hidden variant.
    writeIndex(sysRoot, QStringLiteral("Oxygen"),
               "[Icon Theme]\nName=Oxygen\nDirectories=16x16/apps\n");
    writeIndex(sysRoot, QStringLiteral("HiddenPair"),
               "[Icon Theme]\nName=Hidden Pair\nDirectories=16x16/apps\n");
    writeIndex(sysRoot, QStringLiteral("HiddenPair-Dark"),
               "[Icon Theme]\nName=Hidden Pair Dark\nHidden=true\nDirectories=16x16/apps\n");

    // Orphan dark theme with no light/base sibling.
    writeIndex(sysRoot, QStringLiteral("Orphan-Dark"),
               "[Icon Theme]\nName=Orphan Dark\nDirectories=16x16/apps\n");

    // User root overrides sysRoot metadata (e.g. hides a system variant).
    writeIndex(userRoot, QStringLiteral("OverrideTest"),
               "[Icon Theme]\nName=Override Test\nDirectories=16x16/apps\n");
    writeIndex(userRoot, QStringLiteral("OverrideTest-Dark"),
               "[Icon Theme]\nName=Override Test Dark\nHidden=true\nDirectories=16x16/apps\n");
    writeIndex(sysRoot, QStringLiteral("OverrideTest-Dark"),
               "[Icon Theme]\nName=Override Test Dark\nDirectories=16x16/apps\n");

    const auto installed = iconthemepair::discoverThemes({userRoot, sysRoot});

    // Metadata parsing checks.
    EXPECT(installed.value(QStringLiteral("Papirus")).followsColorScheme, "Papirus FollowsColorScheme parsed");
    EXPECT(!installed.value(QStringLiteral("Breeze_Light")).hasDirectories, "cursor-only theme has no Directories");
    EXPECT(installed.value(QStringLiteral("HiddenPair-Dark")).hidden, "Hidden=true parsed");
    EXPECT(installed.value(QStringLiteral("OverrideTest-Dark")).hidden, "user root takes precedence over sys root");

    // 3-way family: Papirus <-> Papirus-Dark <-> Papirus-Light.
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Papirus"), true, installed) == QStringLiteral("Papirus-Dark"),
           "Papirus -> dark resolves Papirus-Dark");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Papirus"), false, installed) == QStringLiteral("Papirus-Light"),
           "Papirus -> light resolves Papirus-Light");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Papirus-Dark"), false, installed) == QStringLiteral("Papirus-Light"),
           "Papirus-Dark -> light resolves Papirus-Light");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Papirus-Light"), true, installed) == QStringLiteral("Papirus-Dark"),
           "Papirus-Light -> dark resolves Papirus-Dark");
    const auto papirusPair = iconthemepair::describePair(QStringLiteral("Papirus"), installed);
    EXPECT(papirusPair.hasPair() && papirusPair.lightVariant == QStringLiteral("Papirus-Light")
           && papirusPair.darkVariant == QStringLiteral("Papirus-Dark"),
           "describePair reports Papirus-Light / Papirus-Dark");

    // 2-way dark-only family: breeze <-> breeze-dark, ignoring cursor-only Breeze_Light.
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("breeze"), true, installed) == QStringLiteral("breeze-dark"),
           "breeze -> dark resolves breeze-dark");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("breeze-dark"), false, installed) == QStringLiteral("breeze"),
           "breeze-dark -> light resolves breeze (not cursor-only Breeze_Light)");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("breeze"), false, installed) == QStringLiteral("breeze"),
           "breeze -> light stays breeze");

    // 2-way light-only family: Numix <-> Numix-Light.
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Numix"), false, installed) == QStringLiteral("Numix-Light"),
           "Numix -> light resolves Numix-Light");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Numix-Light"), true, installed) == QStringLiteral("Numix"),
           "Numix-Light -> dark resolves base Numix");

    // 2-way suffix-only family: Fluent-purple-dark <-> Fluent-purple-light.
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Fluent-purple-dark"), false, installed)
           == QStringLiteral("Fluent-purple-light"),
           "suffix-only dark -> light");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Fluent-purple-light"), true, installed)
           == QStringLiteral("Fluent-purple-dark"),
           "suffix-only light -> dark");

    // Underscore separator family.
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("My_Icons"), true, installed) == QStringLiteral("My_Icons_dark"),
           "underscore dark variant matched");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("My_Icons_dark"), false, installed) == QStringLiteral("My_Icons"),
           "underscore dark -> base light");

    // Single theme, hidden variant, user-hidden override, orphan, and edge inputs stay unchanged.
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Oxygen"), true, installed) == QStringLiteral("Oxygen"),
           "single theme unchanged on dark");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Oxygen"), false, installed) == QStringLiteral("Oxygen"),
           "single theme unchanged on light");
    EXPECT(!iconthemepair::describePair(QStringLiteral("Oxygen"), installed).hasPair(),
           "single theme has no pair");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("HiddenPair"), true, installed) == QStringLiteral("HiddenPair"),
           "hidden variant is skipped");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("OverrideTest"), true, installed) == QStringLiteral("OverrideTest"),
           "user-hidden variant is skipped");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Orphan-Dark"), false, installed) == QStringLiteral("Orphan-Dark"),
           "orphan dark theme stays unchanged when no base/light exists");
    EXPECT(iconthemepair::resolveVariant(QString(), true, installed).isEmpty(), "empty input unchanged");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("-Dark"), false, installed) == QStringLiteral("-Dark"),
           "bare suffix without stem stays unchanged");

    // Minimal install with only Papirus (no Papirus-Dark / Papirus-Light) leaves Papirus intact.
    QHash<QString, iconthemepair::ThemeInfo> minimal;
    minimal.insert(QStringLiteral("Papirus"), {QStringLiteral("Papirus"), false, true, true});
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Papirus"), true, minimal) == QStringLiteral("Papirus"),
           "Papirus without installed dark variant stays Papirus");
    EXPECT(iconthemepair::resolveVariant(QStringLiteral("Papirus"), false, minimal) == QStringLiteral("Papirus"),
           "Papirus without installed light variant stays Papirus");

    return foresttest::finish("icon_theme_pair");
}
