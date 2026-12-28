// SPDX-License-Identifier: LGPL-3.0-or-later
//
// Forest theme format, shared by Forest and Biome: layer chain (theme.conf
// parent_themes), [Palette] -> QPalette, and per-layer CSS concatenation.
// Header-only; Qt Core + Gui only.

#pragma once

#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QList>
#include <QPalette>
#include <QSet>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QStringView>

#include <algorithm>
#include <cmath>
#include <optional>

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

inline constexpr int kMinUiSize = 75;
inline constexpr int kMaxUiSize = 250;
inline constexpr int kDefaultUiSize = 100;
inline constexpr double kMinUiScale = kMinUiSize / 100.0;
inline constexpr double kMaxUiScale = kMaxUiSize / 100.0;
inline constexpr char kUiSizeKey[] = "ui_size";
inline constexpr char kUiTextSizeKey[] = "ui_text_size";

struct UiScale {
    int uiPercent = kDefaultUiSize;
    int textPercent = kDefaultUiSize;

    double uiScale() const { return uiPercent / 100.0; }
    double textScale() const { return textPercent / 100.0; }
    bool operator==(const UiScale &other) const {
        return uiPercent == other.uiPercent && textPercent == other.textPercent;
    }
    bool operator!=(const UiScale &other) const { return !(*this == other); }
};

inline std::optional<int> readUiSizePercent(const QSettings &conf, const QString &key) {
    if (!conf.contains(key))
        return std::nullopt;
    bool ok = false;
    const int value = conf.value(key).toInt(&ok);
    if (!ok || value <= 0)
        return std::nullopt;
    return std::clamp(value, kMinUiSize, kMaxUiSize);
}

inline UiScale readUiScale(const QSettings &conf) {
    const int ui = readUiSizePercent(conf, QLatin1String(kUiSizeKey)).value_or(kDefaultUiSize);
    const int text = readUiSizePercent(conf, QLatin1String(kUiTextSizeKey)).value_or(ui);
    return {ui, text};
}

inline int scalePx(int px, double scale) {
    if (px <= 0)
        return px;
    return std::max(1, static_cast<int>(std::lround(px * scale)));
}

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

namespace detail {

constexpr int kMaxScaleExprDepth = 32;

enum class ScaleMode {
    None,
    Fixed,
    Ui,
    Text,
    ForcedUi,
    ForcedText,
};

enum class LengthUnit {
    None,
    Px,
    Pt,
    Other,
};

struct ScaleCtx {
    double uiScale = 1.0;
    double textScale = 1.0;
    double baseFontPt = 10.0;
    bool isIdentityUi = true;
    bool isIdentityText = true;
};

struct ParsedLength {
    double value = 0.0;
    LengthUnit unit = LengthUnit::None;
};

inline bool isAsciiAlpha(QChar c) {
    const ushort u = c.unicode();
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z');
}

inline bool isAsciiDigit(QChar c) {
    const ushort u = c.unicode();
    return u >= '0' && u <= '9';
}

inline bool isIdentChar(QChar c) {
    return isAsciiAlpha(c) || isAsciiDigit(c) || c == QLatin1Char('_') || c == QLatin1Char('-');
}

inline double normalizeScale(double s) {
    if (!std::isfinite(s) || s <= 0.0)
        return 1.0;
    return std::clamp(s, 0.1, 16.0);
}

inline double resolveBaseFontPt(double baseFontPt) {
    if (std::isfinite(baseFontPt) && baseFontPt > 0.0)
        return baseFontPt;
    // Use qobject_cast: QCoreApplication::instance() is non-null even without a QGuiApplication.
    if (qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        const double pt = QGuiApplication::font().pointSizeF();
        if (pt > 0.0)
            return pt;
    }
    return defaultSystemFontSize();
}

inline QString formatDecimal(double value) {
    const double rounded = std::round(value * 100.0) / 100.0;
    const double clean = (rounded == 0.0) ? 0.0 : rounded;
    if (std::floor(clean) == clean && std::abs(clean) < 1e9)
        return QString::number(static_cast<long long>(clean));
    QString s = QString::number(clean, 'f', 2);
    while (s.endsWith(QLatin1Char('0')))
        s.chop(1);
    if (s.endsWith(QLatin1Char('.')))
        s.chop(1);
    return s;
}

inline qsizetype skipCssComment(QStringView s, qsizetype i) {
    i += 2;
    while (i + 1 < s.size()) {
        if (s[i] == QLatin1Char('*') && s[i + 1] == QLatin1Char('/'))
            return i + 2;
        ++i;
    }
    return s.size();
}

inline qsizetype skipCssString(QStringView s, qsizetype i) {
    const QChar quote = s[i++];
    while (i < s.size()) {
        if (s[i] == QLatin1Char('\\') && i + 1 < s.size()) {
            i += 2;
            continue;
        }
        if (s[i++] == quote)
            return i;
    }
    return s.size();
}

inline qsizetype findMatchingParen(QStringView s, qsizetype openIdx) {
    int depth = 1;
    qsizetype i = openIdx + 1;
    while (i < s.size()) {
        const QChar c = s[i];
        if (c == QLatin1Char('/') && i + 1 < s.size() && s[i + 1] == QLatin1Char('*')) {
            i = skipCssComment(s, i);
        } else if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
            i = skipCssString(s, i);
        } else if (c == QLatin1Char('(')) {
            ++depth;
            ++i;
        } else if (c == QLatin1Char(')')) {
            if (--depth == 0)
                return i;
            ++i;
        } else {
            ++i;
        }
    }
    return -1;
}

inline QString stripCommentsAndTrim(QStringView s) {
    QString out;
    out.reserve(s.size());
    qsizetype i = 0;
    while (i < s.size()) {
        if (s[i] == QLatin1Char('/') && i + 1 < s.size() && s[i + 1] == QLatin1Char('*')) {
            i = skipCssComment(s, i);
        } else {
            out.append(s[i++]);
        }
    }
    return out.trimmed();
}

inline ScaleMode propertyScaleMode(QStringView prop) {
    auto eq = [&](QLatin1String name) {
        return prop.compare(name, Qt::CaseInsensitive) == 0;
    };
    if (eq(QLatin1String("font-size")) || eq(QLatin1String("font")))
        return ScaleMode::Text;

    if (eq(QLatin1String("width")) || eq(QLatin1String("height"))
        || eq(QLatin1String("min-width")) || eq(QLatin1String("max-width"))
        || eq(QLatin1String("min-height")) || eq(QLatin1String("max-height"))
        || eq(QLatin1String("padding")) || eq(QLatin1String("padding-top"))
        || eq(QLatin1String("padding-right")) || eq(QLatin1String("padding-bottom"))
        || eq(QLatin1String("padding-left"))
        || eq(QLatin1String("margin")) || eq(QLatin1String("margin-top"))
        || eq(QLatin1String("margin-right")) || eq(QLatin1String("margin-bottom"))
        || eq(QLatin1String("margin-left"))
        || eq(QLatin1String("border-radius"))
        || eq(QLatin1String("border-top-left-radius"))
        || eq(QLatin1String("border-top-right-radius"))
        || eq(QLatin1String("border-bottom-left-radius"))
        || eq(QLatin1String("border-bottom-right-radius"))
        || eq(QLatin1String("spacing")) || eq(QLatin1String("icon-size"))
        || eq(QLatin1String("top")) || eq(QLatin1String("right"))
        || eq(QLatin1String("bottom")) || eq(QLatin1String("left"))
        || eq(QLatin1String("qproperty-iconsize"))
        || eq(QLatin1String("qproperty-stackoffset"))
        || eq(QLatin1String("qproperty-indentation"))
        || eq(QLatin1String("qproperty-shadowradius"))) {
        return ScaleMode::Ui;
    }
    return ScaleMode::None;
}

inline LengthUnit classifyUnit(QStringView unit) {
    if (unit.isEmpty())
        return LengthUnit::None;
    if (unit.compare(QLatin1String("px"), Qt::CaseInsensitive) == 0)
        return LengthUnit::Px;
    if (unit.compare(QLatin1String("pt"), Qt::CaseInsensitive) == 0)
        return LengthUnit::Pt;
    return LengthUnit::Other;
}

inline bool startsNumber(QStringView s, qsizetype i) {
    if (i >= s.size())
        return false;
    if (isAsciiDigit(s[i]))
        return true;
    if (s[i] == QLatin1Char('.'))
        return i + 1 < s.size() && isAsciiDigit(s[i + 1]);
    if (s[i] == QLatin1Char('+') || s[i] == QLatin1Char('-')) {
        if (i + 1 >= s.size())
            return false;
        if (isAsciiDigit(s[i + 1]))
            return true;
        return s[i + 1] == QLatin1Char('.') && i + 2 < s.size() && isAsciiDigit(s[i + 2]);
    }
    return false;
}

inline bool parseSingleLength(QStringView raw, ParsedLength &out) {
    const QString cleaned = stripCommentsAndTrim(raw);
    const QStringView s(cleaned);
    if (s.isEmpty() || !startsNumber(s, 0))
        return false;
    qsizetype i = 0;
    if (s[i] == QLatin1Char('+') || s[i] == QLatin1Char('-'))
        ++i;
    while (i < s.size() && isAsciiDigit(s[i]))
        ++i;
    if (i < s.size() && s[i] == QLatin1Char('.')) {
        ++i;
        while (i < s.size() && isAsciiDigit(s[i]))
            ++i;
    }
    const QStringView numView = s.left(i);
    const QStringView unitView = s.mid(i);
    const LengthUnit unit = classifyUnit(unitView);
    if (unit == LengthUnit::Other)
        return false;
    bool ok = false;
    const double val = numView.toDouble(&ok);
    if (!ok || !std::isfinite(val))
        return false;
    out = {val, unit};
    return true;
}

inline void scaleLengthToken(QStringView rawTok, double num, QStringView unitView,
                             ScaleMode mode, const ScaleCtx &ctx, QString &out) {
    const LengthUnit unit = classifyUnit(unitView);
    if (unit == LengthUnit::Other || !std::isfinite(num) || num == 0.0) {
        out.append(rawTok);
        return;
    }

    double factor = 1.0;
    switch (mode) {
    case ScaleMode::None:
    case ScaleMode::Fixed:
        out.append(rawTok);
        return;
    case ScaleMode::Ui:
        if (ctx.isIdentityUi) {
            out.append(rawTok);
            return;
        }
        // Keep hairlines (<= 1px) and the 9999px "no maximum" idiom untouched.
        if ((unit == LengthUnit::Px || unit == LengthUnit::None)
            && (std::abs(num) <= 1.0 || std::abs(num) >= 9999.0)) {
            out.append(rawTok);
            return;
        }
        factor = ctx.uiScale;
        break;
    case ScaleMode::ForcedUi:
        if (ctx.isIdentityUi) {
            out.append(rawTok);
            return;
        }
        factor = ctx.uiScale;
        break;
    case ScaleMode::Text:
    case ScaleMode::ForcedText:
        if (unit == LengthUnit::None || ctx.isIdentityText) {
            out.append(rawTok);
            return;
        }
        factor = ctx.textScale;
        break;
    }

    const double scaled = num * factor;
    if (unit == LengthUnit::Pt) {
        if (!std::isfinite(scaled) || std::abs(scaled) > 1e6) {
            out.append(rawTok);
            return;
        }
        const double clamped = (num > 0.0 && scaled < 0.5) ? 0.5 : scaled;
        out.append(formatDecimal(clamped));
        out.append(unitView);
        return;
    }

    if (!std::isfinite(scaled) || std::abs(scaled) > 1e9) {
        out.append(rawTok);
        return;
    }
    long rounded = std::lround(scaled);
    if (rounded == 0)
        rounded = (num > 0.0) ? 1 : -1;
    out.append(QString::number(rounded));
    out.append(unitView);
}

inline QList<QStringView> splitTopLevelComma(QStringView s) {
    QList<QStringView> parts;
    int depth = 0;
    qsizetype start = 0;
    qsizetype i = 0;
    while (i < s.size()) {
        const QChar c = s[i];
        if (c == QLatin1Char('/') && i + 1 < s.size() && s[i + 1] == QLatin1Char('*')) {
            i = skipCssComment(s, i);
        } else if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
            i = skipCssString(s, i);
        } else if (c == QLatin1Char('(')) {
            ++depth;
            ++i;
        } else if (c == QLatin1Char(')')) {
            if (depth > 0)
                --depth;
            ++i;
        } else if (c == QLatin1Char(',') && depth == 0) {
            parts.append(s.mid(start, i - start));
            start = i + 1;
            ++i;
        } else {
            ++i;
        }
    }
    parts.append(s.mid(start));
    return parts;
}

inline void processValue(QStringView val, ScaleMode mode, const ScaleCtx &ctx, int depth, QString &out) {
    qsizetype i = 0;
    while (i < val.size()) {
        const QChar c = val[i];
        if (c == QLatin1Char('/') && i + 1 < val.size() && val[i + 1] == QLatin1Char('*')) {
            const qsizetype end = skipCssComment(val, i);
            out.append(val.mid(i, end - i));
            i = end;
            continue;
        }
        if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
            const qsizetype end = skipCssString(val, i);
            out.append(val.mid(i, end - i));
            i = end;
            continue;
        }
        if (c == QLatin1Char('#')) {
            const qsizetype start = i++;
            while (i < val.size() && isIdentChar(val[i]))
                ++i;
            out.append(val.mid(start, i - start));
            continue;
        }
        if (isAsciiAlpha(c) || c == QLatin1Char('_')
            || (c == QLatin1Char('-') && i + 1 < val.size()
                && (isAsciiAlpha(val[i + 1]) || val[i + 1] == QLatin1Char('_') || val[i + 1] == QLatin1Char('-')))) {
            const qsizetype start = i++;
            while (i < val.size() && isIdentChar(val[i]))
                ++i;
            const QStringView ident = val.mid(start, i - start);
            if (i < val.size() && val[i] == QLatin1Char('(')) {
                const qsizetype closeIdx = findMatchingParen(val, i);
                if (closeIdx >= 0 && depth < kMaxScaleExprDepth) {
                    const QStringView inner = val.mid(i + 1, closeIdx - i - 1);
                    if (ident.compare(QLatin1String("fixed"), Qt::CaseInsensitive) == 0) {
                        const QStringView trimmed = inner.trimmed();
                        if (!trimmed.isEmpty()) {
                            processValue(trimmed, ScaleMode::Fixed, ctx, depth + 1, out);
                            i = closeIdx + 1;
                            continue;
                        }
                    } else if (ident.compare(QLatin1String("scaled"), Qt::CaseInsensitive) == 0) {
                        const QStringView trimmed = inner.trimmed();
                        if (!trimmed.isEmpty()) {
                            const ScaleMode forced = (mode == ScaleMode::Text || mode == ScaleMode::ForcedText)
                                ? ScaleMode::ForcedText : ScaleMode::ForcedUi;
                            processValue(trimmed, forced, ctx, depth + 1, out);
                            i = closeIdx + 1;
                            continue;
                        }
                    } else if (ident.compare(QLatin1String("max"), Qt::CaseInsensitive) == 0) {
                        const QList<QStringView> args = splitTopLevelComma(inner);
                        if (args.size() >= 2) {
                            QList<QString> evals;
                            QList<ParsedLength> parsed;
                            bool allOk = true;
                            bool hasPt = false;
                            bool hasPx = false;
                            for (const QStringView arg : args) {
                                QString eval;
                                processValue(arg.trimmed(), mode, ctx, depth + 1, eval);
                                ParsedLength len;
                                if (!parseSingleLength(eval, len)) {
                                    allOk = false;
                                    break;
                                }
                                if (len.unit == LengthUnit::Pt)
                                    hasPt = true;
                                else
                                    hasPx = true;
                                evals.append(stripCommentsAndTrim(eval));
                                parsed.append(len);
                            }
                            if (allOk) {
                                const bool mixed = hasPt && hasPx;
                                auto cmpVal = [mixed](const ParsedLength &l) {
                                    return (mixed && l.unit == LengthUnit::Pt) ? l.value * (96.0 / 72.0) : l.value;
                                };
                                qsizetype best = 0;
                                double bestVal = cmpVal(parsed[0]);
                                for (qsizetype k = 1; k < parsed.size(); ++k) {
                                    const double v = cmpVal(parsed[k]);
                                    if (v > bestVal) {
                                        bestVal = v;
                                        best = k;
                                    }
                                }
                                out.append(evals[best]);
                                i = closeIdx + 1;
                                continue;
                            }
                        }
                    } else {
                        // Other CSS functions (url, rgba, palette, qlineargradient): copy verbatim.
                        out.append(val.mid(start, closeIdx + 1 - start));
                        i = closeIdx + 1;
                        continue;
                    }
                }
                if (closeIdx >= 0) {
                    out.append(val.mid(start, closeIdx + 1 - start));
                    i = closeIdx + 1;
                    continue;
                }
            }
            out.append(ident);
            continue;
        }
        if (startsNumber(val, i)) {
            const qsizetype numStart = i;
            if (val[i] == QLatin1Char('+') || val[i] == QLatin1Char('-'))
                ++i;
            while (i < val.size() && isAsciiDigit(val[i]))
                ++i;
            if (i < val.size() && val[i] == QLatin1Char('.')) {
                ++i;
                while (i < val.size() && isAsciiDigit(val[i]))
                    ++i;
            }
            const qsizetype numEnd = i;
            if (i < val.size() && val[i] == QLatin1Char('.')) {
                out.append(val.mid(numStart, numEnd - numStart));
                continue;
            }
            const qsizetype unitStart = i;
            if (i < val.size() && val[i] == QLatin1Char('%')) {
                ++i;
            } else if (i < val.size() && (isAsciiAlpha(val[i]) || val[i] == QLatin1Char('_'))) {
                while (i < val.size() && isIdentChar(val[i]))
                    ++i;
            }
            const QStringView rawTok = val.mid(numStart, i - numStart);
            const QStringView unitView = val.mid(unitStart, i - unitStart);
            bool ok = false;
            const double num = val.mid(numStart, numEnd - numStart).toDouble(&ok);
            if (ok)
                scaleLengthToken(rawTok, num, unitView, mode, ctx, out);
            else
                out.append(rawTok);
            continue;
        }
        out.append(val[i++]);
    }
}

inline void processBlock(QStringView s, qsizetype &i, const ScaleCtx &ctx, QString &out) {
    while (i < s.size()) {
        if (s[i].isSpace()) {
            out.append(s[i++]);
            continue;
        }
        if (s[i] == QLatin1Char('/') && i + 1 < s.size() && s[i + 1] == QLatin1Char('*')) {
            const qsizetype end = skipCssComment(s, i);
            out.append(s.mid(i, end - i));
            i = end;
            continue;
        }
        if (s[i] == QLatin1Char('}')) {
            out.append(s[i++]);
            return;
        }
        if (s[i] == QLatin1Char(';')) {
            out.append(s[i++]);
            continue;
        }

        // Scan for property colon before ';', '}', or '{'.
        const qsizetype declStart = i;
        qsizetype pos = i;
        while (pos < s.size()) {
            const QChar c = s[pos];
            if (c == QLatin1Char('/') && pos + 1 < s.size() && s[pos + 1] == QLatin1Char('*')) {
                pos = skipCssComment(s, pos);
            } else if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
                pos = skipCssString(s, pos);
            } else if (c == QLatin1Char(':') || c == QLatin1Char(';')
                       || c == QLatin1Char('}') || c == QLatin1Char('{')) {
                break;
            } else {
                ++pos;
            }
        }

        if (pos >= s.size() || s[pos] != QLatin1Char(':')) {
            out.append(s.mid(declStart, pos - declStart));
            i = pos;
            if (pos < s.size() && s[pos] == QLatin1Char(';')) {
                out.append(s[i++]);
            } else if (pos < s.size() && s[pos] == QLatin1Char('}')) {
                out.append(s[i++]);
                return;
            } else if (pos < s.size() && s[pos] == QLatin1Char('{')) {
                return;
            }
            continue;
        }

        const QString propName = stripCommentsAndTrim(s.mid(declStart, pos - declStart));
        out.append(s.mid(declStart, pos + 1 - declStart));
        const qsizetype valStart = pos + 1;
        qsizetype valEnd = valStart;
        while (valEnd < s.size()) {
            const QChar c = s[valEnd];
            if (c == QLatin1Char('/') && valEnd + 1 < s.size() && s[valEnd + 1] == QLatin1Char('*')) {
                valEnd = skipCssComment(s, valEnd);
            } else if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
                valEnd = skipCssString(s, valEnd);
            } else if (c == QLatin1Char(';') || c == QLatin1Char('}')) {
                break;
            } else {
                ++valEnd;
            }
        }

        processValue(s.mid(valStart, valEnd - valStart), propertyScaleMode(propName), ctx, 0, out);
        i = valEnd;
        if (i < s.size() && s[i] == QLatin1Char(';'))
            out.append(s[i++]);
    }
}

inline QString processCss(QStringView css, const ScaleCtx &ctx) {
    QString out;
    out.reserve(css.size() + 64);
    if (!ctx.isIdentityText) {
        const double scaledPt = std::max(1.0, ctx.baseFontPt * ctx.textScale);
        out += QStringLiteral("* { font-size: ") + formatDecimal(scaledPt) + QStringLiteral("pt; }\n");
    }

    qsizetype i = 0;
    while (i < css.size()) {
        const QChar c = css[i];
        if (c == QLatin1Char('/') && i + 1 < css.size() && css[i + 1] == QLatin1Char('*')) {
            const qsizetype end = skipCssComment(css, i);
            out.append(css.mid(i, end - i));
            i = end;
        } else if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
            const qsizetype end = skipCssString(css, i);
            out.append(css.mid(i, end - i));
            i = end;
        } else if (c == QLatin1Char('{')) {
            out.append(css[i++]);
            processBlock(css, i, ctx, out);
        } else {
            out.append(css[i++]);
        }
    }
    return out;
}

} // namespace detail

// Scales a QSS string and resolves fixed(), scaled(), and max().
// `textScale` <= 0 follows `scale`; `baseFontPt` <= 0 uses QGuiApplication::font().
inline QString scaleStylesheet(const QString &css, double scale = 1.0, double textScale = 0.0,
                               double baseFontPt = 0.0) {
    if (css.trimmed().isEmpty())
        return css;
    const double ui = detail::normalizeScale(scale);
    const double text = (std::isfinite(textScale) && textScale > 0.0)
        ? detail::normalizeScale(textScale) : ui;
    const detail::ScaleCtx ctx{
        ui,
        text,
        detail::resolveBaseFontPt(baseFontPt),
        std::abs(ui - 1.0) <= 1e-6,
        std::abs(text - 1.0) <= 1e-6,
    };
    return detail::processCss(css, ctx);
}

// Concatenates `<layer>/<file>.css` over the layers, for each file in turn;
// missing files are skipped. Scales lengths and resolves fixed()/scaled()/max().
inline QString stylesheet(const QString &dir, const QStringList &layers, const QStringList &files,
                          double scale = 1.0, double textScale = 0.0, double baseFontPt = 0.0) {
    QString sheet;
    for (const QString &file : files) {
        for (const QString &layer : layers) {
            QFile f(QDir(dir).filePath(layer + "/" + file + ".css"));
            if (f.open(QIODevice::ReadOnly | QIODevice::Text))
                sheet += "\n" + QString::fromUtf8(f.readAll());
        }
    }
    return scaleStylesheet(sheet, scale, textScale, baseFontPt);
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
