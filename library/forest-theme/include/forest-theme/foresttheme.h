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
#include <QFont>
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
inline QString defaultSystemFontFamily() { return QStringLiteral("DejaVu Sans"); }
inline constexpr double defaultSystemFontSize() { return 10.0; }
inline QString defaultFixedFontFamily() { return QStringLiteral("JetBrains Mono"); }
inline constexpr double defaultFixedFontSize() { return 10.0; }
inline constexpr double kMinFontSize = 6.0;
inline constexpr double kMaxFontSize = 36.0;

struct FontSpec {
    QString family;
    double size = 10.0;
    QString style;

    bool operator==(const FontSpec &other) const {
        return family == other.family && size == other.size && style == other.style;
    }
    bool operator!=(const FontSpec &other) const {
        return !(*this == other);
    }
};

inline FontSpec defaultSystemFont() {
    return {defaultSystemFontFamily(), defaultSystemFontSize(), {}};
}

inline FontSpec defaultFixedFont() {
    return {defaultFixedFontFamily(), defaultFixedFontSize(), {}};
}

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

namespace detail {

inline QString sanitizeFontField(const QString &raw) {
    QString out;
    out.reserve(raw.size());
    for (const QChar ch : raw) {
        if (ch.unicode() < 0x20 || ch == QLatin1Char('"'))
            continue;
        out.append(ch);
    }
    return out.trimmed();
}

// Regular style names stay empty so QFont::styleName() doesn't suppress bold/italic matching.
inline QString normalizeFontStyle(const QString &raw) {
    const QString s = sanitizeFontField(raw);
    if (s.isEmpty()
        || s.compare(QLatin1String("Regular"), Qt::CaseInsensitive) == 0
        || s.compare(QLatin1String("Normal"), Qt::CaseInsensitive) == 0
        || s.compare(QLatin1String("Book"), Qt::CaseInsensitive) == 0
        || s.compare(QLatin1String("Roman"), Qt::CaseInsensitive) == 0) {
        return {};
    }
    return s;
}

inline double clampFontSize(double size, double fallback) {
    if (!std::isfinite(size) || size <= 0.0)
        return fallback;
    return std::clamp(size, kMinFontSize, kMaxFontSize);
}

inline FontSpec normalizeFontSpec(const FontSpec &spec, const FontSpec &fallback) {
    const QString family = sanitizeFontField(spec.family);
    return {
        family.isEmpty() ? fallback.family : family,
        clampFontSize(spec.size, fallback.size),
        normalizeFontStyle(spec.style),
    };
}

inline FontSpec readFontSpec(const QSettings &conf, const QString &familyKey, const QString &sizeKey,
                             const QString &styleKey, const FontSpec &fallback) {
    const QString family = sanitizeFontField(conf.value(familyKey).toString());
    bool ok = false;
    const double rawSize = conf.value(sizeKey).toDouble(&ok);
    const double size = ok ? clampFontSize(rawSize, fallback.size) : fallback.size;
    const QString style = normalizeFontStyle(conf.value(styleKey).toString());
    return {family.isEmpty() ? fallback.family : family, size, style};
}

inline void writeFontSpec(QSettings &conf, const QString &familyKey, const QString &sizeKey,
                          const QString &styleKey, const FontSpec &spec, const FontSpec &fallback) {
    const FontSpec norm = normalizeFontSpec(spec, fallback);
    if (norm == fallback) {
        conf.remove(familyKey);
        conf.remove(sizeKey);
        conf.remove(styleKey);
        return;
    }
    conf.setValue(familyKey, norm.family);
    if (std::floor(norm.size) == norm.size)
        conf.setValue(sizeKey, static_cast<int>(norm.size));
    else
        conf.setValue(sizeKey, norm.size);
    if (norm.style.isEmpty())
        conf.remove(styleKey);
    else
        conf.setValue(styleKey, norm.style);
}

} // namespace detail

inline FontSpec readSystemFont(const QSettings &conf) {
    return detail::readFontSpec(conf, QStringLiteral("fonts/ui_family"),
                                QStringLiteral("fonts/ui_size"),
                                QStringLiteral("fonts/ui_style"),
                                defaultSystemFont());
}

inline FontSpec readFixedFont(const QSettings &conf) {
    return detail::readFontSpec(conf, QStringLiteral("fonts/fixed_family"),
                                QStringLiteral("fonts/fixed_size"),
                                QStringLiteral("fonts/fixed_style"),
                                defaultFixedFont());
}

inline void writeSystemFont(QSettings &conf, const FontSpec &spec) {
    detail::writeFontSpec(conf, QStringLiteral("fonts/ui_family"),
                          QStringLiteral("fonts/ui_size"),
                          QStringLiteral("fonts/ui_style"),
                          spec, defaultSystemFont());
}

inline void writeFixedFont(QSettings &conf, const FontSpec &spec) {
    detail::writeFontSpec(conf, QStringLiteral("fonts/fixed_family"),
                          QStringLiteral("fonts/fixed_size"),
                          QStringLiteral("fonts/fixed_style"),
                          spec, defaultFixedFont());
}

inline QString formatFontSize(double size) {
    const double clamped = detail::clampFontSize(size, defaultSystemFontSize());
    if (std::floor(clamped) == clamped)
        return QString::number(static_cast<int>(clamped));
    return QString::number(clamped, 'g', 4);
}

inline QString pangoFontDescription(const FontSpec &spec) {
    const FontSpec norm = detail::normalizeFontSpec(spec, defaultSystemFont());
    const QString sizeStr = formatFontSize(norm.size);
    if (norm.style.isEmpty())
        return norm.family + QLatin1Char(' ') + sizeStr;
    return norm.family + QLatin1Char(' ') + norm.style + QLatin1Char(' ') + sizeStr;
}

inline QFont toQFont(const FontSpec &spec, bool fixed = false) {
    const FontSpec fallback = fixed ? defaultFixedFont() : defaultSystemFont();
    const FontSpec norm = detail::normalizeFontSpec(spec, fallback);
    // Use QFont(family), not QFont(), so calling this in a QPlatformTheme ctor doesn't snapshot app_font early.
    QFont font(norm.family);
    font.setPointSizeF(norm.size);
    if (!norm.style.isEmpty())
        font.setStyleName(norm.style);
    if (fixed)
        font.setStyleHint(QFont::TypeWriter);
    return font;
}

} // namespace foresttheme
