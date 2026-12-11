// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef ICONTHEMEPAIR_H
#define ICONTHEMEPAIR_H

#include <QHash>
#include <QString>
#include <QStringList>

namespace iconthemepair {

struct ThemeInfo {
    QString id;
    bool hidden = false;
    bool hasDirectories = false;
    bool followsColorScheme = false;
};

struct PairInfo {
    QString lightVariant;
    QString darkVariant;

    bool hasPair() const {
        return !lightVariant.isEmpty() && !darkVariant.isEmpty() && lightVariant != darkVariant;
    }
};

QStringList defaultSearchRoots();
QHash<QString, ThemeInfo> discoverThemes(const QStringList &searchRoots = defaultSearchRoots());

// Resolves the dark or light sibling for `currentTheme` from valid installed icon themes.
// Returns `currentTheme` unchanged when no matching installed variant exists.
QString resolveVariant(const QString &currentTheme, bool dark,
                       const QHash<QString, ThemeInfo> &installed);

PairInfo describePair(const QString &currentTheme,
                      const QHash<QString, ThemeInfo> &installed);

} // namespace iconthemepair

#endif // ICONTHEMEPAIR_H
