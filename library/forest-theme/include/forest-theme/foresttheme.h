// SPDX-License-Identifier: LGPL-3.0-or-later
//
// Forest theme format, shared by Forest and Biome: layer chain (theme.conf
// parent_themes), [Palette] -> QPalette, and per-layer CSS concatenation.
// Header-only; Qt Core + Gui only.

#pragma once

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QPalette>
#include <QSet>
#include <QSettings>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace foresttheme {

inline QString defaultDir() { return QStringLiteral("/usr/share/forest/themes"); }
inline QString defaultTheme() { return QStringLiteral("Round-Dark"); }
inline QString defaultIconTheme() { return QStringLiteral("Papirus"); }

struct Info {
    QString id;          // directory name (stored in config)
    QString name;        // display name from theme.conf, or id
    QString description;
};

// Visible themes (without hidden=true) in `dir`, sorted by directory name.
inline QList<Info> list(const QString &dir = defaultDir()) {
    QList<Info> result;
    const QDir themeDir(dir);
    for (const QString &entry : themeDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString confPath = themeDir.filePath(entry + "/theme.conf");
        if (!QFileInfo::exists(confPath))
            continue;
        QSettings conf(confPath, QSettings::IniFormat);
        if (conf.value("hidden", false).toBool())
            continue;
        result.append({
            entry,
            conf.value("name", entry).toString(),
            conf.value("description").toString(),
        });
    }
    return result;
}

namespace detail {

inline bool isValidLayerName(const QString &name) {
    return !name.isEmpty() && name != QLatin1String(".") && name != QLatin1String("..")
        && !name.contains(QLatin1Char('/')) && !name.contains(QLatin1Char('\\'));
}

inline void collectChain(const QString &dir, const QString &name, QSet<QString> &visited, QStringList &out) {
    const QString trimmed = name.trimmed();
    if (!isValidLayerName(trimmed) || visited.contains(trimmed))
        return;
    visited.insert(trimmed);
    const QString confPath = QDir(dir).filePath(trimmed + "/theme.conf");
    if (QFileInfo::exists(confPath)) {
        QSettings conf(confPath, QSettings::IniFormat);
        const QStringList parents = conf.value("parent_themes").toStringList();
        for (const QString &parent : parents)
            collectChain(dir, parent, visited, out);
    }
    out.append(trimmed);
}

} // namespace detail

// parent_themes in load order, then `name` itself (cycle- and traversal-safe).
inline QStringList chain(const QString &dir, const QString &name) {
    QSet<QString> visited;
    QStringList layers;
    detail::collectChain(dir, name, visited, layers);
    return layers;
}

// Concatenates `<layer>/<file>.css` over the layers, for each file in turn;
// missing files are skipped.
inline QString stylesheet(const QString &dir, const QStringList &layers, const QStringList &files) {
    QString sheet;
    for (const QString &file : files) {
        for (const QString &layer : layers) {
            QFile f(QDir(dir).filePath(layer + "/" + file + ".css"));
            if (f.open(QIODevice::ReadOnly | QIODevice::Text))
                sheet += "\n" + QString::fromUtf8(f.readAll());
        }
    }
    return sheet;
}

namespace detail {

struct PaletteEntry {
    const char *key;
    QPalette::ColorGroup group;
    QList<QPalette::ColorRole> roles;
};

// theme.conf [Palette] keys -> roles.
inline const QList<PaletteEntry> &paletteEntries() {
    static const QList<PaletteEntry> entries = {
        {"window", QPalette::All, {QPalette::Window}},
        {"base", QPalette::All, {QPalette::Base}},
        {"alternate_base", QPalette::All, {QPalette::AlternateBase}},
        {"button", QPalette::All, {QPalette::Button}},
        {"tooltip_base", QPalette::All, {QPalette::ToolTipBase}},
        {"text", QPalette::All, {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText}},
        {"disabled_text", QPalette::Disabled, {QPalette::WindowText, QPalette::Text, QPalette::ButtonText, QPalette::ToolTipText}},
        {"placeholder_text", QPalette::All, {QPalette::PlaceholderText}},
        {"highlight", QPalette::All, {QPalette::Highlight, QPalette::Accent}},
        {"highlighted_text", QPalette::All, {QPalette::HighlightedText}},
        {"link", QPalette::All, {QPalette::Link}},
        {"light", QPalette::All, {QPalette::Light}},
        {"midlight", QPalette::All, {QPalette::Midlight}},
        {"mid", QPalette::All, {QPalette::Mid}},
        {"dark", QPalette::All, {QPalette::Dark}},
        {"shadow", QPalette::All, {QPalette::Shadow}},
    };
    return entries;
}

} // namespace detail

// `base` with each layer's [Palette] applied in order, later layers winning.
// *found is set if any color was applied.
inline QPalette palette(const QString &dir, const QStringList &layers, const QPalette &base, bool *found = nullptr) {
    QPalette pal = base;
    bool any = false;
    for (const QString &layer : layers) {
        QSettings conf(QDir(dir).filePath(layer + "/theme.conf"), QSettings::IniFormat);
        conf.beginGroup("Palette");
        for (const auto &entry : detail::paletteEntries()) {
            if (!conf.contains(entry.key))
                continue;
            const QColor color(conf.value(entry.key).toString());
            if (!color.isValid())
                continue;
            for (QPalette::ColorRole role : entry.roles)
                pal.setColor(entry.group, role, color);
            any = true;
        }
    }
    if (found)
        *found = any;
    return pal;
}

// Reads `color_scheme` (dark/light) across layers, later layers winning;
// falls back to the window palette luminance when omitted.
inline Qt::ColorScheme colorScheme(const QString &dir, const QStringList &layers) {
    Qt::ColorScheme scheme = Qt::ColorScheme::Unknown;
    for (const QString &layer : layers) {
        QSettings conf(QDir(dir).filePath(layer + "/theme.conf"), QSettings::IniFormat);
        const QString val = conf.value("color_scheme").toString().trimmed().toLower();
        if (val == QLatin1String("dark"))
            scheme = Qt::ColorScheme::Dark;
        else if (val == QLatin1String("light"))
            scheme = Qt::ColorScheme::Light;
    }
    if (scheme != Qt::ColorScheme::Unknown)
        return scheme;
    bool found = false;
    const QPalette pal = palette(dir, layers, QPalette(), &found);
    if (!found)
        return Qt::ColorScheme::Unknown;
    return pal.color(QPalette::Window).lightness() < 128 ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light;
}

// Reads `[Palette] highlight` across layers, later layers winning.
inline QColor accentColor(const QString &dir, const QStringList &layers) {
    QColor accent;
    for (const QString &layer : layers) {
        QSettings conf(QDir(dir).filePath(layer + "/theme.conf"), QSettings::IniFormat);
        conf.beginGroup("Palette");
        const QColor color(conf.value("highlight").toString());
        if (color.isValid())
            accent = color;
    }
    return accent;
}

// WCAG 2.x relative luminance in [0, 1] for an sRGB color.
inline double relativeLuminance(const QColor &color) {
    const QColor rgb = color.toRgb();
    auto linearize = [](double c) {
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linearize(rgb.redF())
         + 0.7152 * linearize(rgb.greenF())
         + 0.0722 * linearize(rgb.blueF());
}

// WCAG 2.x contrast ratio in [1, 21] between two colors.
inline double contrastRatio(const QColor &a, const QColor &b) {
    const double la = relativeLuminance(a);
    const double lb = relativeLuminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

// Contrasting foreground (dark or white) for text/icons drawn over `accent`.
inline QColor highlightedTextFor(const QColor &accent) {
    const QColor dark(0x1e, 0x1e, 0x1e);
    const QColor light(Qt::white);
    return contrastRatio(accent, dark) > contrastRatio(accent, light) ? dark : light;
}

// Overrides Highlight, Accent and HighlightedText on `pal` when `accent` is valid.
inline void applyAccent(QPalette &pal, const QColor &accent) {
    if (!accent.isValid())
        return;
    const QColor opaque(accent.red(), accent.green(), accent.blue());
    pal.setColor(QPalette::All, QPalette::Highlight, opaque);
    pal.setColor(QPalette::All, QPalette::Accent, opaque);
    pal.setColor(QPalette::All, QPalette::HighlightedText, highlightedTextFor(opaque));
}

} // namespace foresttheme
