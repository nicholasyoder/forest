// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include <forest-theme/foresttheme.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QPalette>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextStream>

#include <cmath>
#include <limits>

namespace {

void writeFile(const QString &path, const char *text) {
    EXPECT(QDir().mkpath(QFileInfo(path).absolutePath()), "mkpath for theme fixture");
    QFile f(path);
    EXPECT(f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text), "open theme fixture");
    QTextStream(&f) << text;
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);

    QTemporaryDir root;
    EXPECT(root.isValid(), "temp dir created");
    const QString dir = root.path();

    // Multi-layer theme hierarchy with hidden base layers and visible variants.
    writeFile(dir + "/base/theme.conf",
        "[General]\nname=Base\nhidden=true\n\n[Palette]\nwindow=#202020\ntext=#eeeeee\nhighlight=#3366cc\n");
    writeFile(dir + "/base/forest.css", "/* base forest */\n");
    writeFile(dir + "/base/shared.css", "/* base shared */\n");

    writeFile(dir + "/mid/theme.conf",
        "[General]\nname=Mid\nhidden=true\nparent_themes=base\ncolor_scheme=dark\n\n[Palette]\nwindow=#111111\n");
    writeFile(dir + "/mid/forest.css", "/* mid forest */\n");

    writeFile(dir + "/leaf/theme.conf",
        "[General]\nname=Leaf Theme\ndescription=Test leaf\nparent_themes=base, mid\n\n"
        "[Palette]\nhighlight=#64aa64\ndisabled_text=#777777\ninvalid_key=#ff00ff\nbase=notacolor\n");
    writeFile(dir + "/leaf/forest.css", "/* leaf forest */\n");
    writeFile(dir + "/leaf/shared.css", "/* leaf shared */\n");

    writeFile(dir + "/light-fallback/theme.conf",
        "[General]\nname=Light Fallback\n\n[Palette]\nwindow=#f0f0f0\n");

    // Visible theme listing skips hidden layers and sorts by directory name.
    const QList<foresttheme::Info> visible = foresttheme::list(dir);
    EXPECT(visible.size() == 2, "list() returns only non-hidden themes");
    if (visible.size() == 2) {
        EXPECT(visible[0].id == "leaf" && visible[0].name == "Leaf Theme", "leaf listed first");
        EXPECT(visible[1].id == "light-fallback" && visible[1].name == "Light Fallback", "light-fallback listed second");
    }

    // chain() resolves parents in load order, deduplicates diamond base, puts target last.
    const QStringList layers = foresttheme::chain(dir, "leaf");
    EXPECT(layers == QStringList({"base", "mid", "leaf"}), "chain() deduplicates diamond and preserves order");

    // Cyclic parents terminate without duplicates.
    writeFile(dir + "/cyc-a/theme.conf", "[General]\nparent_themes=cyc-b, cyc-a\n");
    writeFile(dir + "/cyc-b/theme.conf", "[General]\nparent_themes=cyc-a\n");
    const QStringList cyc = foresttheme::chain(dir, "cyc-a");
    EXPECT(cyc.size() == 2 && cyc.contains("cyc-a") && cyc.contains("cyc-b"), "cyclic parents terminate cleanly");
    EXPECT(cyc.last() == "cyc-a", "requested theme remains last in cyclic chain");

    // Missing parent and missing theme don't crash; traversal names are rejected.
    writeFile(dir + "/missing-parent/theme.conf", "[General]\nparent_themes=no-such-parent, ../escape, a/b\n");
    const QStringList mp = foresttheme::chain(dir, "missing-parent");
    EXPECT(mp == QStringList({"no-such-parent", "missing-parent"}), "invalid path-traversal parents dropped");
    EXPECT(foresttheme::chain(dir, "../escape").isEmpty(), "path-traversal theme name rejected");
    EXPECT(foresttheme::chain(dir, "").isEmpty(), "empty theme name rejected");
    EXPECT(foresttheme::chain(dir, "nonexistent") == QStringList({"nonexistent"}), "missing theme yields self only");

    // Stylesheet concatenation: files are outer loop, layers are inner loop.
    const QString css = foresttheme::stylesheet(dir, layers, {"forest", "shared"});
    const qsizetype pBaseForest = css.indexOf("/* base forest */");
    const qsizetype pMidForest = css.indexOf("/* mid forest */");
    const qsizetype pLeafForest = css.indexOf("/* leaf forest */");
    const qsizetype pBaseShared = css.indexOf("/* base shared */");
    const qsizetype pLeafShared = css.indexOf("/* leaf shared */");
    EXPECT(pBaseForest >= 0 && pBaseForest < pMidForest && pMidForest < pLeafForest, "component CSS follows layer order");
    EXPECT(pLeafForest < pBaseShared && pBaseShared < pLeafShared, "shared.css follows all component CSS layers");

    // Palette override precedence and invalid value handling.
    bool found = false;
    QPalette basePal;
    basePal.setColor(QPalette::Base, QColor("#abcdef"));
    const QPalette pal = foresttheme::palette(dir, layers, basePal, &found);
    EXPECT(found, "palette sets found=true");
    EXPECT(pal.color(QPalette::Window) == QColor("#111111"), "mid window overrides base");
    EXPECT(pal.color(QPalette::Text) == QColor("#eeeeee"), "base text inherited");
    EXPECT(pal.color(QPalette::Highlight) == QColor("#64aa64"), "leaf highlight overrides base");
    EXPECT(pal.color(QPalette::Accent) == QColor("#64aa64"), "highlight sets Accent role too");
    EXPECT(pal.color(QPalette::Disabled, QPalette::Text) == QColor("#777777"), "disabled_text sets Disabled group");
    EXPECT(pal.color(QPalette::Base) == QColor("#abcdef"), "invalid color keeps base palette value");

    bool missingFound = true;
    foresttheme::palette(dir, {"nonexistent"}, basePal, &missingFound);
    EXPECT(!missingFound, "missing theme sets found=false");

    // colorScheme(): explicit key wins over luminance; omitted falls back to window luminance.
    EXPECT(foresttheme::colorScheme(dir, layers) == Qt::ColorScheme::Dark, "explicit dark color_scheme");
    EXPECT(foresttheme::colorScheme(dir, {"light-fallback"}) == Qt::ColorScheme::Light, "luminance fallback -> light");
    EXPECT(foresttheme::colorScheme(dir, {"base"}) == Qt::ColorScheme::Dark, "luminance fallback -> dark");
    EXPECT(foresttheme::colorScheme(dir, {"nonexistent"}) == Qt::ColorScheme::Unknown, "unknown when no palette");

    // accentColor() and applyAccent().
    EXPECT(foresttheme::accentColor(dir, layers) == QColor("#64aa64"), "accentColor reads latest highlight");
    EXPECT(!foresttheme::accentColor(dir, {"nonexistent"}).isValid(), "missing accentColor is invalid");

    QPalette accented = pal;
    foresttheme::applyAccent(accented, QColor(0xff, 0xee, 0x00, 0x80)); // bright yellow w/ alpha
    EXPECT(accented.color(QPalette::Highlight) == QColor(0xff, 0xee, 0x00), "applyAccent strips alpha");
    EXPECT(accented.color(QPalette::Accent) == QColor(0xff, 0xee, 0x00), "applyAccent sets Accent");
    EXPECT(accented.color(QPalette::HighlightedText) == QColor(0x1e, 0x1e, 0x1e), "bright accent gets dark text");

    foresttheme::applyAccent(accented, QColor(0x10, 0x20, 0x40));
    EXPECT(accented.color(QPalette::HighlightedText) == QColor(Qt::white), "dark accent gets white text");

    // Invalid accent leaves palette untouched.
    const QColor before = accented.color(QPalette::Highlight);
    foresttheme::applyAccent(accented, QColor());
    EXPECT(accented.color(QPalette::Highlight) == before, "invalid accent is a no-op");

    // WCAG luminance & contrast bounds.
    EXPECT(std::abs(foresttheme::relativeLuminance(Qt::black) - 0.0) < 1e-6, "black luminance == 0");
    EXPECT(std::abs(foresttheme::relativeLuminance(Qt::white) - 1.0) < 1e-6, "white luminance == 1");
    EXPECT(std::abs(foresttheme::contrastRatio(Qt::black, Qt::white) - 21.0) < 1e-4, "black/white contrast == 21");
    EXPECT(std::abs(foresttheme::contrastRatio(Qt::gray, Qt::gray) - 1.0) < 1e-6, "identical color contrast == 1");
    for (int r = 0; r <= 255; r += 51) {
        for (int g = 0; g <= 255; g += 51) {
            for (int b = 0; b <= 255; b += 51) {
                const QColor c(r, g, b);
                const QColor fg = foresttheme::highlightedTextFor(c);
                const QColor other = (fg == Qt::white) ? QColor(0x1e, 0x1e, 0x1e) : QColor(Qt::white);
                const double ratio = foresttheme::contrastRatio(c, fg);
                EXPECT(ratio >= foresttheme::contrastRatio(c, other), "highlightedTextFor picks higher contrast");
                EXPECT(ratio >= 4.0, "highlightedTextFor contrast >= 4.0 across sRGB cube");
            }
        }
    }

    // Font config defaults, round-trip, normalization, clamping, and Pango/QFont conversion.
    {
        const QString fontConfPath = dir + "/Forest.conf";
        QSettings emptyConf(fontConfPath, QSettings::IniFormat);
        EXPECT(foresttheme::readSystemFont(emptyConf) == foresttheme::defaultSystemFont(),
               "empty conf returns default system font");
        EXPECT(foresttheme::readFixedFont(emptyConf) == foresttheme::defaultFixedFont(),
               "empty conf returns default fixed font");

        const foresttheme::FontSpec uiCustom{QStringLiteral("Inter"), 11.0, {}};
        const foresttheme::FontSpec fixedCustom{QStringLiteral("Fira Code"), 10.5, QStringLiteral("Medium")};
        foresttheme::writeSystemFont(emptyConf, uiCustom);
        foresttheme::writeFixedFont(emptyConf, fixedCustom);
        emptyConf.sync();

        QSettings reread(fontConfPath, QSettings::IniFormat);
        EXPECT(foresttheme::readSystemFont(reread) == uiCustom, "system font round-trips");
        EXPECT(foresttheme::readFixedFont(reread) == fixedCustom, "fixed font with fractional size & style round-trips");
        EXPECT(!reread.contains("fonts/ui_style"), "empty regular style omitted from config");

        // Regular style aliases normalize to empty so QFont::styleName() stays unset.
        foresttheme::writeSystemFont(reread, {QStringLiteral("Noto Sans"), 12.0, QStringLiteral("Regular")});
        EXPECT(foresttheme::readSystemFont(reread).style.isEmpty(), "Regular style normalizes to empty");
        foresttheme::writeSystemFont(reread, {QStringLiteral("Noto Sans"), 12.0, QStringLiteral("Book")});
        EXPECT(foresttheme::readSystemFont(reread).style.isEmpty(), "Book style normalizes to empty");

        // Resetting to defaults removes keys cleanly.
        foresttheme::writeSystemFont(reread, foresttheme::defaultSystemFont());
        foresttheme::writeFixedFont(reread, foresttheme::defaultFixedFont());
        reread.sync();
        QSettings afterReset(fontConfPath, QSettings::IniFormat);
        EXPECT(!afterReset.contains("fonts/ui_family") && !afterReset.contains("fonts/ui_size"),
               "default system font removes config keys");
        EXPECT(!afterReset.contains("fonts/fixed_family") && !afterReset.contains("fonts/fixed_size"),
               "default fixed font removes config keys");

        // Out-of-range, non-numeric, and dirty inputs clamp or fall back safely.
        QSettings badConf(dir + "/BadFonts.conf", QSettings::IniFormat);
        badConf.setValue("fonts/ui_family", "   ");
        badConf.setValue("fonts/ui_size", "notanumber");
        badConf.setValue("fonts/fixed_family", "Hack\"\nEvil");
        badConf.setValue("fonts/fixed_size", 200);
        EXPECT(foresttheme::readSystemFont(badConf) == foresttheme::defaultSystemFont(),
               "blank family and non-numeric size fall back to defaults");
        const foresttheme::FontSpec clampedFixed = foresttheme::readFixedFont(badConf);
        EXPECT(clampedFixed.family == QStringLiteral("HackEvil"), "control chars and quotes stripped from family");
        EXPECT(clampedFixed.size == foresttheme::kMaxFontSize, "oversize font clamps to kMaxFontSize");

        badConf.setValue("fonts/fixed_size", 2);
        EXPECT(foresttheme::readFixedFont(badConf).size == foresttheme::kMinFontSize,
               "tiny font clamps to kMinFontSize");
        badConf.setValue("fonts/fixed_size", -5);
        EXPECT(foresttheme::readFixedFont(badConf).size == foresttheme::defaultFixedFontSize(),
               "negative size falls back to default");

        // Pango descriptions and QFont construction.
        EXPECT(foresttheme::pangoFontDescription(foresttheme::defaultSystemFont()) == QStringLiteral("DejaVu Sans 10"),
               "default UI Pango string");
        EXPECT(foresttheme::pangoFontDescription(foresttheme::defaultFixedFont()) == QStringLiteral("JetBrains Mono 10"),
               "default monospace Pango string");
        EXPECT(foresttheme::pangoFontDescription(fixedCustom) == QStringLiteral("Fira Code Medium 10.5"),
               "fractional size and style Pango string");

        const QFont qUi = foresttheme::toQFont({QStringLiteral("DejaVu Sans"), 11.0, QStringLiteral("Regular")}, false);
        EXPECT(qUi.family() == QStringLiteral("DejaVu Sans") && qUi.pointSizeF() == 11.0 && qUi.styleName().isEmpty(),
               "regular UI QFont keeps styleName empty");
        const QFont qFixed = foresttheme::toQFont(fixedCustom, true);
        EXPECT(qFixed.family() == QStringLiteral("Fira Code") && qFixed.pointSizeF() == 10.5
               && qFixed.styleName() == QStringLiteral("Medium") && qFixed.styleHint() == QFont::TypeWriter,
               "fixed QFont sets TypeWriter hint and non-regular styleName");
        const QFont qNan = foresttheme::toQFont({QString(), std::numeric_limits<double>::quiet_NaN(), {}}, true);
        EXPECT(qNan.family() == foresttheme::defaultFixedFontFamily()
               && qNan.pointSizeF() == foresttheme::defaultFixedFontSize(),
               "NaN size and empty family fall back safely");
    }

    // CSS scaling preprocessor: lengths, exemptions, text size, fixed/scaled/max, malformed inputs.
    {
        // Empty / whitespace-only CSS stays untouched even when textScale != 1.0 (Biome missing-file contract).
        EXPECT(foresttheme::scaleStylesheet(QString(), 1.5, 1.5, 10.0).isEmpty(), "empty CSS stays empty");
        EXPECT(foresttheme::scaleStylesheet(QStringLiteral("   \n\t "), 1.5, 1.5, 10.0) == QStringLiteral("   \n\t "),
               "whitespace-only CSS stays untouched");

        // At 100%, ordinary CSS is returned byte-for-byte unchanged with no * { font-size } rule.
        const QString sample = QStringLiteral(
            "/* comment with width: 20px */\n"
            "#panel[orientation=\"vertical\"] {\n"
            "    min-height: 30;\n"
            "    max-height: 9999px;\n"
            "    padding: 3px 4px;\n"
            "    margin: -4px 0px;\n"
            "    border: 1px solid palette(mid);\n"
            "    border-width: 2px;\n"
            "    border-radius: 3px;\n"
            "    border-top-left-radius: 14px;\n"
            "    spacing: 6px;\n"
            "    icon-size: 22px;\n"
            "    left: 8px;\n"
            "    top: 4px;\n"
            "    qproperty-iconSize: 22px 22px;\n"
            "    qproperty-stackOffset: 4;\n"
            "    qproperty-indentation: 24;\n"
            "    qproperty-shadowRadius: 15;\n"
            "    qproperty-shadowBlur: 24;\n"
            "    qproperty-shadowOffsetY: 6;\n"
            "    qproperty-icon: url(/usr/share/forest/themes/base-dark/icons/close-normal.svg);\n"
            "    background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 rgba(0,0,0, 0%), stop:1 #27ae60);\n"
            "    font-size: 8.5pt;\n"
            "}\n"
            "#sep { min-width: 1px; max-width: 1px; height: 1px; padding: 1px 3px; width: 0; }\n"
            "#relative { width: 50%; margin-left: 1.5em; padding-right: 2ex; font: 700 10pt \"DejaVu Sans\"; }\n"
            "#noSemi { padding: 4px }\n");

        EXPECT(foresttheme::scaleStylesheet(sample) == sample, "100% leaves plain CSS byte-for-byte identical");
        EXPECT(foresttheme::scaleStylesheet(sample, 1.0, 1.0, 10.0) == sample, "explicit 1.0/1.0 is identical");

        // 150% UI + text (textScale omitted -> follows scale).
        const QString s150 = foresttheme::scaleStylesheet(sample, 1.5, 0.0, 10.0);
        EXPECT(s150.startsWith(QStringLiteral("* { font-size: 15pt; }\n")), "150% prepends universal font-size rule");
        EXPECT(s150.contains(QStringLiteral("/* comment with width: 20px */")), "comments untouched");
        EXPECT(s150.contains(QStringLiteral("min-height: 45;")), "unitless min-height scaled");
        EXPECT(s150.contains(QStringLiteral("max-height: 9999px;")), "9999px idiom preserved");
        EXPECT(s150.contains(QStringLiteral("padding: 5px 6px;")), "padding shorthand scaled");
        EXPECT(s150.contains(QStringLiteral("margin: -6px 0px;")), "negative margin scaled and 0px preserved");
        EXPECT(s150.contains(QStringLiteral("border: 1px solid palette(mid);")), "border shorthand unscaled");
        EXPECT(s150.contains(QStringLiteral("border-width: 2px;")), "border-width unscaled by default");
        EXPECT(s150.contains(QStringLiteral("border-radius: 5px;")), "border-radius scaled");
        EXPECT(s150.contains(QStringLiteral("border-top-left-radius: 21px;")), "corner radius scaled");
        EXPECT(s150.contains(QStringLiteral("spacing: 9px;")), "spacing scaled");
        EXPECT(s150.contains(QStringLiteral("icon-size: 33px;")), "icon-size scaled");
        EXPECT(s150.contains(QStringLiteral("left: 12px;")), "sub-control left offset scaled");
        EXPECT(s150.contains(QStringLiteral("top: 6px;")), "sub-control top offset scaled");
        EXPECT(s150.contains(QStringLiteral("qproperty-iconSize: 33px 33px;")), "qproperty-iconSize scaled");
        EXPECT(s150.contains(QStringLiteral("qproperty-stackOffset: 6;")), "qproperty-stackOffset scaled");
        EXPECT(s150.contains(QStringLiteral("qproperty-indentation: 36;")), "qproperty-indentation scaled");
        EXPECT(s150.contains(QStringLiteral("qproperty-shadowRadius: 23;")), "qproperty-shadowRadius scaled");
        EXPECT(s150.contains(QStringLiteral("qproperty-shadowBlur: 24;")), "qproperty-shadowBlur unscaled");
        EXPECT(s150.contains(QStringLiteral("qproperty-shadowOffsetY: 6;")), "qproperty-shadowOffsetY unscaled");
        EXPECT(s150.contains(QStringLiteral("url(/usr/share/forest/themes/base-dark/icons/close-normal.svg)")),
               "url() untouched");
        EXPECT(s150.contains(QStringLiteral("qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 rgba(0,0,0, 0%), stop:1 #27ae60)")),
               "gradient and hex color untouched");
        EXPECT(s150.contains(QStringLiteral("font-size: 12.75pt;")), "fractional pt font-size scaled");
        EXPECT(s150.contains(QStringLiteral("min-width: 1px; max-width: 1px; height: 1px; padding: 1px 5px; width: 0;")),
               "hairlines (<=1px) and 0 preserved while 3px scales");
        EXPECT(s150.contains(QStringLiteral("width: 50%; margin-left: 1.5em; padding-right: 2ex; font: 700 15pt \"DejaVu Sans\";")),
               "%, em, ex and font weight untouched while font shorthand pt scales");
        EXPECT(s150.contains(QStringLiteral("#noSemi { padding: 6px }")), "declaration without trailing semicolon scaled");

        // Independent UI scale vs text scale.
        const QString uiOnly = foresttheme::scaleStylesheet(sample, 1.5, 1.0, 10.0);
        EXPECT(!uiOnly.startsWith(QStringLiteral("* { font-size:")), "textScale=1.0 omits universal font-size rule");
        EXPECT(uiOnly.contains(QStringLiteral("min-height: 45;")), "uiOnly scales UI lengths");
        EXPECT(uiOnly.contains(QStringLiteral("font-size: 8.5pt;")), "uiOnly leaves font-size at 100%");

        const QString textOnly = foresttheme::scaleStylesheet(sample, 1.0, 1.25, 12.0);
        EXPECT(textOnly.startsWith(QStringLiteral("* { font-size: 15pt; }\n")), "textOnly uses explicit baseFontPt");
        EXPECT(textOnly.contains(QStringLiteral("min-height: 30;")), "textOnly leaves UI lengths at 100%");
        EXPECT(textOnly.contains(QStringLiteral("font-size: 10.63pt;")), "textOnly scales font-size");

        // Default baseFontPt under QCoreApplication (no QGuiApplication) uses defaultSystemFontSize().
        const QString defaultBase = foresttheme::scaleStylesheet(QStringLiteral("#a { padding: 4px; }"), 1.0, 1.5);
        EXPECT(defaultBase.startsWith(QStringLiteral("* { font-size: 15pt; }\n")),
               "QCoreApplication fallback uses defaultSystemFontSize()");

        // fixed(), scaled(), and max() — resolved at 100% as well as scaled factors.
        const QString fnCss = QStringLiteral(
            "#a {\n"
            "    min-width: fixed(50px);\n"
            "    padding: fixed(4px 8px);\n"
            "    margin: fixed(2px) 4px;\n"
            "    border-width: scaled(2px);\n"
            "    border: scaled(2px) solid palette(mid);\n"
            "    height: scaled(1px);\n"
            "    qproperty-shadowBlur: scaled(24);\n"
            "    font-size: fixed(8pt);\n"
            "}\n"
            "#b {\n"
            "    min-width: max(40px, fixed(36px));\n"
            "    border-width: max(scaled(2px), 1px);\n"
            "    font-size: max(8pt, fixed(7pt));\n"
            "    padding: max(4px, fixed(3px)) max(10px, fixed(8px), 6px);\n"
            "    margin: max(-4px, fixed(-6px)) 0px;\n"
            "    min-height: max(30, fixed(24px));\n"
            "    max-width: max(10px, max(fixed(14px), 8px));\n"
            "}\n"
            "#c {\n"
            "    font-size: max(8pt, fixed(10px));\n"
            "}\n");

        const QString fn100 = foresttheme::scaleStylesheet(fnCss, 1.0, 1.0, 10.0);
        EXPECT(!fn100.contains(QStringLiteral("fixed(")) && !fn100.contains(QStringLiteral("scaled("))
               && !fn100.contains(QStringLiteral("max(")),
               "all functions resolved even at 100%");
        EXPECT(fn100.contains(QStringLiteral("min-width: 50px;")), "100% fixed(50px)");
        EXPECT(fn100.contains(QStringLiteral("padding: 4px 8px;")), "100% fixed(4px 8px)");
        EXPECT(fn100.contains(QStringLiteral("margin: 2px 4px;")), "100% fixed(2px) 4px");
        EXPECT(fn100.contains(QStringLiteral("border-width: 2px;")), "100% scaled(2px)");
        EXPECT(fn100.contains(QStringLiteral("border: 2px solid palette(mid);")), "100% border scaled(2px)");
        EXPECT(fn100.contains(QStringLiteral("height: 1px;")), "100% scaled(1px)");
        EXPECT(fn100.contains(QStringLiteral("qproperty-shadowBlur: 24;")), "100% scaled(24)");
        EXPECT(fn100.contains(QStringLiteral("font-size: 8pt;")), "100% fixed(8pt)");
        EXPECT(fn100.contains(QStringLiteral("min-width: 40px;")), "100% max(40px, fixed(36px))");
        EXPECT(fn100.contains(QStringLiteral("min-height: 30;")), "100% max(30, fixed(24px))");
        EXPECT(fn100.contains(QStringLiteral("max-width: 14px;")), "100% nested max");
        EXPECT(fn100.contains(QStringLiteral("font-size: 8pt;")), "100% max(8pt, fixed(10px)) -> 8pt (~10.67px) wins");

        const QString fn75 = foresttheme::scaleStylesheet(fnCss, 0.75, 0.75, 10.0);
        EXPECT(fn75.contains(QStringLiteral("min-width: 50px;")), "75% fixed(50px) stays 50px");
        EXPECT(fn75.contains(QStringLiteral("margin: 2px 3px;")), "75% fixed(2px) stays 2px while 4px -> 3px");
        EXPECT(fn75.contains(QStringLiteral("border-width: 2px;")), "75% scaled(2px) -> 1.5 -> 2px");
        EXPECT(fn75.contains(QStringLiteral("qproperty-shadowBlur: 18;")), "75% scaled(24) -> 18");
        EXPECT(fn75.contains(QStringLiteral("min-width: 36px;")), "75% max(30px, fixed(36px)) -> 36px");
        EXPECT(fn75.contains(QStringLiteral("font-size: 7pt;")), "75% max(6pt, fixed(7pt)) -> 7pt");
        EXPECT(fn75.contains(QStringLiteral("padding: 3px 8px;")), "75% variadic max -> 3px 8px");
        EXPECT(fn75.contains(QStringLiteral("min-height: 24px;")), "75% max(23, fixed(24px)) -> 24px");
        EXPECT(fn75.contains(QStringLiteral("font-size: 10px;")), "75% max(6pt=8px, fixed(10px)) -> 10px wins");

        const QString fn200 = foresttheme::scaleStylesheet(fnCss, 2.0, 2.0, 10.0);
        EXPECT(fn200.contains(QStringLiteral("min-width: 50px;")), "200% fixed(50px) stays 50px");
        EXPECT(fn200.contains(QStringLiteral("border-width: 4px;")), "200% scaled(2px) -> 4px");
        EXPECT(fn200.contains(QStringLiteral("border: 4px solid palette(mid);")), "200% border scaled(2px) -> 4px");
        EXPECT(fn200.contains(QStringLiteral("height: 2px;")), "200% scaled(1px) bypasses hairline exemption");
        EXPECT(fn200.contains(QStringLiteral("qproperty-shadowBlur: 48;")), "200% scaled(24) -> 48");
        EXPECT(fn200.contains(QStringLiteral("min-width: 80px;")), "200% max(80px, fixed(36px)) -> 80px");
        EXPECT(fn200.contains(QStringLiteral("font-size: 16pt;")), "200% max(16pt, fixed(7pt)) -> 16pt");
        EXPECT(fn200.contains(QStringLiteral("margin: -6px 0px;")), "200% max(-8px, fixed(-6px)) -> -6px");
        EXPECT(fn200.contains(QStringLiteral("max-width: 20px;")), "200% nested max -> 20px");

        // stylesheet() forwards scale and textScale through theme layers.
        writeFile(dir + "/scaled-theme/theme.conf", "[General]\nname=Scaled\n");
        writeFile(dir + "/scaled-theme/forest.css",
                  "#box { min-width: 20px; border: scaled(2px) solid red; padding: max(4px, fixed(5px)); }\n");
        const QString layered100 = foresttheme::stylesheet(dir, {"scaled-theme"}, {"forest"});
        EXPECT(layered100.contains(QStringLiteral("min-width: 20px; border: 2px solid red; padding: 5px;")),
               "stylesheet() default 100% resolves functions");
        const QString layered150 = foresttheme::stylesheet(dir, {"scaled-theme"}, {"forest"}, 1.5, 1.0, 10.0);
        EXPECT(layered150.contains(QStringLiteral("min-width: 30px; border: 3px solid red; padding: 6px;")),
               "stylesheet() scales lengths and resolves functions");

        // Defensive handling of invalid scales, identifier lookalikes, and malformed CSS.
        const double nan = std::numeric_limits<double>::quiet_NaN();
        const double inf = std::numeric_limits<double>::infinity();
        EXPECT(foresttheme::scaleStylesheet(QStringLiteral("#a { width: 20px; }"), nan, nan)
                   == QStringLiteral("#a { width: 20px; }"),
               "NaN scales fall back to 1.0");
        EXPECT(foresttheme::scaleStylesheet(QStringLiteral("#a { width: 20px; }"), -1.0, 0.0)
                   == QStringLiteral("#a { width: 20px; }"),
               "non-positive scales fall back to 1.0");
        EXPECT(foresttheme::scaleStylesheet(QStringLiteral("#a { width: 20px; }"), inf, 1.0)
                   == QStringLiteral("#a { width: 20px; }"),
               "infinite scale falls back to 1.0");
        const QString lookalikes = QStringLiteral("#a { background: prefixed(10px) unscaled(10px) my_max(10px, 20px); }");
        EXPECT(foresttheme::scaleStylesheet(lookalikes, 2.0, 1.0) == lookalikes,
               "prefixed/unscaled/my_max are not matched as fixed/scaled/max");
        // Malformed / deeply nested inputs never crash or hang.
        QString deep = QStringLiteral("10px");
        for (int k = 0; k < 50; ++k)
            deep = QStringLiteral("max(") + deep + QStringLiteral(", 5px)");
        EXPECT(!foresttheme::scaleStylesheet(QStringLiteral("#a { width: ") + deep + QStringLiteral("; }"), 1.5, 1.0).isEmpty(),
               "deeply nested max() terminates safely");
        EXPECT(!foresttheme::scaleStylesheet(QStringLiteral("#a { width: fixed(10px; /* unclosed \"str"), 1.5, 1.0).isEmpty(),
               "unterminated tokens terminate safely");
    }

    // Real repository themes: 100% identity and multi-scale invariants across all visible themes & components.
    {
        const QString themesDir = QStringLiteral(TEST_THEMES_DIR);
        const QList<foresttheme::Info> repoThemes = foresttheme::list(themesDir);
        EXPECT(repoThemes.size() >= 4, "repository has visible themes");
        const QStringList components = {
            QStringLiteral("forest"), QStringLiteral("settings"), QStringLiteral("login"),
            QStringLiteral("logout"), QStringLiteral("biome"), QStringLiteral("shared"),
        };
        for (const foresttheme::Info &info : repoThemes) {
            const QStringList chain = foresttheme::chain(themesDir, info.id);
            for (const QString &comp : components) {
                QString raw;
                for (const QString &layer : chain) {
                    QFile f(QDir(themesDir).filePath(layer + "/" + comp + ".css"));
                    if (f.open(QIODevice::ReadOnly | QIODevice::Text))
                        raw += "\n" + QString::fromUtf8(f.readAll());
                }
                const QString at100 = foresttheme::stylesheet(themesDir, chain, {comp}, 1.0, 1.0, 10.0);
                EXPECT(at100 == raw, "real theme 100% matches raw CSS");

                for (const double s : {0.75, 1.5, 2.5}) {
                    const QString scaled = foresttheme::stylesheet(themesDir, chain, {comp}, s, 0.0, 10.0);
                    EXPECT(scaled.count(QLatin1Char('{')) == scaled.count(QLatin1Char('}')),
                           "scaled theme keeps balanced braces");
                    EXPECT(!scaled.contains(QStringLiteral("fixed("))
                           && !scaled.contains(QStringLiteral("scaled("))
                           && !scaled.contains(QStringLiteral("max(")),
                           "scaled theme leaves no unresolved scaling functions");
                    EXPECT(!scaled.contains(QStringLiteral("nanpx"), Qt::CaseInsensitive)
                           && !scaled.contains(QStringLiteral("nanpt"), Qt::CaseInsensitive)
                           && !scaled.contains(QStringLiteral("infpx"), Qt::CaseInsensitive)
                           && !scaled.contains(QStringLiteral("infpt"), Qt::CaseInsensitive),
                           "scaled theme contains no NaN/Inf lengths");
                }
            }

            // Spot-check key scaled and preserved rules on forest+shared and biome at 150%.
            const QString forest150 = foresttheme::stylesheet(themesDir, chain, {QStringLiteral("forest"), QStringLiteral("shared")},
                                                              1.5, 0.0, 10.0);
            EXPECT(forest150.contains(QStringLiteral("qproperty-iconSize: 33px 33px;")), "panel iconSize scaled to 33px");
            EXPECT(forest150.contains(QStringLiteral("icon-size: 33px;")), "QMenu icon-size scaled to 33px");
            EXPECT(forest150.contains(QStringLiteral("min-width: 1px;\n    max-width: 1px;")), "#panelSeparator hairline preserved");
            EXPECT(forest150.contains(QStringLiteral("max-height: 9999px;")), "9999px idiom preserved in real theme");
            EXPECT(forest150.contains(QStringLiteral("margin: -6px 0px;")), "QSlider negative margin scaled in real theme");

            const QString biome150 = foresttheme::stylesheet(themesDir, chain, {QStringLiteral("biome")}, 1.5, 0.0, 10.0);
            EXPECT(biome150.contains(QStringLiteral("qproperty-shadowBlur: 24;")), "biome shadowBlur unscaled");
            if (info.id.startsWith(QStringLiteral("Circle")))
                EXPECT(biome150.contains(QStringLiteral("qproperty-shadowRadius: 23;")), "Circle biome shadowRadius scaled");
            else if (info.id.startsWith(QStringLiteral("Round")))
                EXPECT(biome150.contains(QStringLiteral("qproperty-shadowRadius: 5;")), "Round biome shadowRadius scaled");
        }
    }

    // Global UI scale config parsing and pixel scaling helpers.
    {
        const QString iniPath = dir + QStringLiteral("/ui-scale.ini");
        QSettings conf(iniPath, QSettings::IniFormat);
        const foresttheme::UiScale def = foresttheme::readUiScale(conf);
        EXPECT(def.uiPercent == 100 && def.textPercent == 100, "missing ui_size defaults to 100/100");
        EXPECT(!foresttheme::readUiSizePercent(conf, QStringLiteral("ui_size")).has_value(), "absent key is nullopt");

        conf.setValue("ui_size", 150);
        const foresttheme::UiScale autoText = foresttheme::readUiScale(conf);
        EXPECT(autoText.uiPercent == 150 && autoText.textPercent == 150, "auto ui_text_size follows ui_size");

        conf.setValue("ui_text_size", 125);
        const foresttheme::UiScale customText = foresttheme::readUiScale(conf);
        EXPECT(customText.uiPercent == 150 && customText.textPercent == 125, "explicit ui_text_size overrides auto");

        conf.setValue("ui_size", 10);
        conf.setValue("ui_text_size", 999);
        const foresttheme::UiScale clamped = foresttheme::readUiScale(conf);
        EXPECT(clamped.uiPercent == foresttheme::kMinUiSize && clamped.textPercent == foresttheme::kMaxUiSize,
               "out-of-range ui_size and ui_text_size clamp to bounds");

        conf.setValue("ui_size", "bogus");
        conf.setValue("ui_text_size", -5);
        const foresttheme::UiScale invalid = foresttheme::readUiScale(conf);
        EXPECT(invalid.uiPercent == 100 && invalid.textPercent == 100, "invalid/non-positive values fall back to default");

        EXPECT(foresttheme::scalePx(0, 1.5) == 0, "scalePx preserves zero");
        EXPECT(foresttheme::scalePx(-4, 1.5) == -4, "scalePx preserves negative");
        EXPECT(foresttheme::scalePx(32, 1.5) == 48, "scalePx scales 32 * 1.5 to 48");
        EXPECT(foresttheme::scalePx(1, 0.75) == 1, "scalePx floors positive lengths at 1");
    }

    return foresttest::finish("forest_theme");
}
