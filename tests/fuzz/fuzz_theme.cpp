// SPDX-License-Identifier: LGPL-3.0-or-later

#include "fuzz.h"
#include <forest-theme/foresttheme.h>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QPalette>
#include <QSet>
#include <QTemporaryDir>

#include <limits>

namespace {

QString scratchDir() {
    static QTemporaryDir dir;
    FOREST_FUZZ_CHECK(dir.isValid());
    return dir.path();
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    const QString root = scratchDir();
    const QString themeDir = root + QStringLiteral("/fuzz-theme");
    const QString parentDir = root + QStringLiteral("/fuzz-parent");
    QDir().mkpath(themeDir);
    QDir().mkpath(parentDir);

    // Split input across child theme.conf and parent theme.conf to exercise inheritance & cycles.
    const size_t split = size / 2;
    {
        QFile f(themeDir + QStringLiteral("/theme.conf"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write(reinterpret_cast<const char *>(data), static_cast<qint64>(split));
    }
    {
        QFile f(parentDir + QStringLiteral("/theme.conf"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write(reinterpret_cast<const char *>(data + split), static_cast<qint64>(size - split));
    }

    const QStringList layers = foresttheme::chain(root, QStringLiteral("fuzz-theme"));
    // Invariants: no duplicate layers, no path traversal, target layer last.
    QSet<QString> seen;
    for (const QString &layer : layers) {
        FOREST_FUZZ_CHECK(!layer.isEmpty() && !layer.contains('/') && !layer.contains('\\')
                          && layer != QLatin1String(".") && layer != QLatin1String(".."));
        FOREST_FUZZ_CHECK(!seen.contains(layer));
        seen.insert(layer);
    }
    FOREST_FUZZ_CHECK(!layers.isEmpty() && layers.last() == QLatin1String("fuzz-theme"));

    bool found = false;
    QPalette pal = foresttheme::palette(root, layers, QPalette(), &found);
    (void)foresttheme::colorScheme(root, layers);
    const QColor accent = foresttheme::accentColor(root, layers);
    if (accent.isValid()) {
        foresttheme::applyAccent(pal, accent);
        const QColor opaque(accent.red(), accent.green(), accent.blue());
        const QColor fg = pal.color(QPalette::HighlightedText);
        const QColor other = (fg == Qt::white) ? QColor(0x1e, 0x1e, 0x1e) : QColor(Qt::white);
        FOREST_FUZZ_CHECK(foresttheme::contrastRatio(opaque, fg) >= foresttheme::contrastRatio(opaque, other));
        FOREST_FUZZ_CHECK(foresttheme::contrastRatio(opaque, fg) >= 4.0);
    }

    // Also fuzz raw theme names into chain() to ensure traversal rejection.
    const QString rawName = QString::fromUtf8(reinterpret_cast<const char *>(data),
                                              static_cast<qsizetype>(size < 64 ? size : 64));
    for (const QString &layer : foresttheme::chain(root, rawName)) {
        FOREST_FUZZ_CHECK(!layer.contains('/') && !layer.contains('\\')
                          && layer != QLatin1String(".") && layer != QLatin1String(".."));
    }

    // Fuzz the CSS scaling preprocessor across valid and edge-case scales.
    const QString rawCss = QString::fromUtf8(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    (void)foresttheme::scaleStylesheet(rawCss, 1.0, 1.0, 10.0);
    (void)foresttheme::scaleStylesheet(rawCss, 1.5, 0.0, 10.0);
    (void)foresttheme::scaleStylesheet(rawCss, 0.75, 1.25, 10.0);
    (void)foresttheme::scaleStylesheet(rawCss, std::numeric_limits<double>::quiet_NaN(), -1.0, 0.0);

    return 0;
}
