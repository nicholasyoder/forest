// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include <forest-theme/foresttheme.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPalette>
#include <QTemporaryDir>
#include <QTextStream>

#include <cmath>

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

    return foresttest::finish("forest_theme");
}
