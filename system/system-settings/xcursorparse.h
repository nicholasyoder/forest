// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FOREST_XCURSORPARSE_H
#define FOREST_XCURSORPARSE_H

#include <QByteArrayView>
#include <QList>
#include <QString>
#include <QStringList>

namespace xcursor {

inline constexpr int kDefaultCursorSize = 24;
inline constexpr int kMinFallbackSize = 8;
inline constexpr int kMaxFallbackSize = 128;

// Extracts sorted, unique nominal image sizes from an Xcursor binary header + TOC.
QList<int> parseNominalSizes(QByteArrayView data);

// Reads only the header + TOC of an Xcursor regular file and returns its nominal sizes.
QList<int> readFileNominalSizes(const QString &filePath);

// Probes <root>/<themeName>/cursors for nominal sizes across XDG/legacy icon search roots.
QList<int> themeNominalSizes(const QString &themeName, const QStringList &searchDirs);

// Snaps requested to the nearest available nominal size (ties pick the smaller size).
int snapSize(int requested, const QList<int> &availableSizes);

// Steps current by `steps` discrete positions through sorted availableSizes.
int stepSize(int current, int steps, const QList<int> &availableSizes);

} // namespace xcursor

#endif // FOREST_XCURSORPARSE_H
