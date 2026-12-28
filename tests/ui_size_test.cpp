// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "dbus_fakes.h"

#include "forestthemesettings.h"
#include "fstyleloader.h"
#include "listwidget.h"
#include "sizeslider.h"

#include <QApplication>
#include <QCheckBox>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QTemporaryDir>
#include <QVBoxLayout>
#include <QWidget>

namespace {

void mountPage(settings_page *page, QWidget &host)
{
    auto *layout = new QVBoxLayout(&host);
    for (settings_item *item : page->child_items()) {
        if (auto *group = dynamic_cast<settings_widget_group *>(item)) {
            for (settings_item *child : group->child_items()) {
                if (auto *sw = dynamic_cast<settings_widget *>(child))
                    layout->addWidget(sw->widget());
            }
        } else if (auto *sw = dynamic_cast<settings_widget *>(item)) {
            layout->addWidget(sw->widget());
        }
    }
}

void testStyleLoaderScaling()
{
    QSettings forest(QStringLiteral("Forest"), QStringLiteral("Forest"));
    forest.remove(QLatin1String(foresttheme::kUiSizeKey));
    forest.remove(QLatin1String(foresttheme::kUiTextSizeKey));
    forest.sync();

    fstyleloader::apply(QStringLiteral("settings"));
    EXPECT(qFuzzyCompare(fstyleloader::uiScale(), 1.0), "default uiScale is 1.0");
    EXPECT(qFuzzyCompare(fstyleloader::textScale(), 1.0), "default textScale is 1.0");
    EXPECT(fstyleloader::scalePx(32) == 32, "scalePx at 100%");

    ListWidget list;
    list.addItem(QStringLiteral("Round-Dark"));
    list.addItem(QStringLiteral("Circle-Dark"));
    const QString themesDir = QStringLiteral(TEST_THEMES_DIR);
    const QStringList chain = foresttheme::chain(themesDir, foresttheme::defaultTheme());
    qApp->setStyleSheet(foresttheme::stylesheet(
        themesDir, chain, {QStringLiteral("settings"), QStringLiteral("shared")}, 1.0, 1.0));
    list.show();
    foresttest::processFor(20);
    const int baseListHeight = list.minimumHeight();
    EXPECT(baseListHeight > 0, "ListWidget has positive height at 100%");

    forest.setValue(QLatin1String(foresttheme::kUiSizeKey), 150);
    forest.setValue(QLatin1String(foresttheme::kUiTextSizeKey), 175);
    forest.sync();

    fstyleloader::apply(QStringLiteral("settings"));
    EXPECT(qFuzzyCompare(fstyleloader::uiScale(), 1.5), "uiScale reads ui_size=150");
    EXPECT(qFuzzyCompare(fstyleloader::textScale(), 1.75), "textScale reads ui_text_size=175");
    EXPECT(fstyleloader::scalePx(32) == 48, "scalePx scales 32 -> 48 at 150%");

    // Apply from the repo theme tree directly so this works even in chroots without installed themes.
    qApp->setStyleSheet(foresttheme::stylesheet(
        themesDir, chain, {QStringLiteral("settings"), QStringLiteral("shared")},
        fstyleloader::uiScale(), fstyleloader::textScale()));
    EXPECT(qApp->styleSheet().contains(QStringLiteral("qproperty-iconSize: 33px 33px;")),
           "settings category tree icon size scales in CSS");
    EXPECT(qApp->styleSheet().contains(QStringLiteral("min-width: 300px;")),
           "settings category tree min-width scales in CSS");
    EXPECT(qApp->styleSheet().contains(QStringLiteral("* { font-size:")),
           "custom text scale injects base font-size rule");

    foresttest::processFor(20);
    EXPECT(list.minimumHeight() > baseListHeight, "ListWidget recalculates height on StyleChange");

    // Reset back to 100% for the next test.
    forest.remove(QLatin1String(foresttheme::kUiSizeKey));
    forest.remove(QLatin1String(foresttheme::kUiTextSizeKey));
    forest.sync();
    fstyleloader::apply(QStringLiteral("settings"));
}

void testThemePageSizeControls()
{
    ForestThemeSettings plugin;
    settings_page *page = plugin.get_settings_item();
    QWidget host;
    mountPage(page, host);
    host.show();
    page->notify_opened();
    foresttest::processFor(10);

    auto *uiSlider = host.findChild<QSlider *>(QStringLiteral("uiSizeSlider"));
    auto *textSlider = host.findChild<QSlider *>(QStringLiteral("uiTextSizeSlider"));
    auto *textControl = host.findChild<QWidget *>(QStringLiteral("uiTextSizeControl"));
    auto *autoText = host.findChild<QCheckBox *>(QStringLiteral("uiAutoTextSize"));
    auto *resetBtn = host.findChild<QPushButton *>(QStringLiteral("uiSizeResetButton"));
    EXPECT(uiSlider && textSlider && textControl && autoText && resetBtn, "all size controls exist");

    EXPECT(uiSlider->value() == 100, "initial UI size slider is 100%");
    EXPECT(autoText->isChecked(), "automatic text size starts checked");
    EXPECT(textControl->isHidden(), "text size slider hidden when automatic");
    EXPECT(!resetBtn->isEnabled(), "reset disabled at default 100%");

    // Dragging writes Forest.conf + Biome.conf live without rescaling forest-settings until release.
    emit uiSlider->sliderPressed();
    uiSlider->setValue(150);
    emit uiSlider->sliderMoved(150);
    foresttest::processFor(60);
    {
        QSettings forest(QStringLiteral("Forest"), QStringLiteral("Forest"));
        QSettings biome(QStringLiteral("Biome"), QStringLiteral("Biome"));
        EXPECT(forest.value(QLatin1String(foresttheme::kUiSizeKey)).toInt() == 150,
               "live drag writes ui_size=150 to Forest.conf");
        EXPECT(!forest.contains(QLatin1String(foresttheme::kUiTextSizeKey)),
               "automatic text size keeps ui_text_size absent");
        EXPECT(qFuzzyCompare(biome.value(QStringLiteral("Theme/scale")).toDouble(), 1.5),
               "live drag writes Theme/scale=1.5 to Biome.conf");
        EXPECT(!biome.contains(QStringLiteral("Theme/text_scale")),
               "automatic text size keeps Theme/text_scale absent in Biome.conf");
    }
    EXPECT(qFuzzyCompare(fstyleloader::uiScale(), 1.0),
           "settings window itself waits for slider release before rescaling");

    emit uiSlider->sliderReleased();
    foresttest::processFor(20);
    EXPECT(qFuzzyCompare(fstyleloader::uiScale(), 1.5), "release applies new scale to settings window");
    EXPECT(resetBtn->isEnabled(), "reset enabled after changing UI size");

    // Unchecking automatic text size exposes slider and writes ui_text_size + Theme/text_scale.
    autoText->setChecked(false);
    foresttest::processFor(20);
    EXPECT(!textControl->isHidden(), "text size slider shown when automatic unchecked");
    EXPECT(textSlider->value() == 150, "text slider initializes to current UI size");

    textSlider->setValue(175);
    foresttest::processFor(20);
    {
        QSettings forest(QStringLiteral("Forest"), QStringLiteral("Forest"));
        QSettings biome(QStringLiteral("Biome"), QStringLiteral("Biome"));
        EXPECT(forest.value(QLatin1String(foresttheme::kUiTextSizeKey)).toInt() == 175,
               "ui_text_size=175 written to Forest.conf");
        EXPECT(qFuzzyCompare(biome.value(QStringLiteral("Theme/text_scale")).toDouble(), 1.75),
               "Theme/text_scale=1.75 written to Biome.conf");
    }
    EXPECT(qFuzzyCompare(fstyleloader::textScale(), 1.75), "settings window picks up text scale 1.75");

    // Reset restores both Forest.conf and Biome.conf cleanly.
    resetBtn->click();
    foresttest::processFor(20);
    {
        QSettings forest(QStringLiteral("Forest"), QStringLiteral("Forest"));
        QSettings biome(QStringLiteral("Biome"), QStringLiteral("Biome"));
        EXPECT(!forest.contains(QLatin1String(foresttheme::kUiSizeKey)), "reset removes ui_size");
        EXPECT(!forest.contains(QLatin1String(foresttheme::kUiTextSizeKey)), "reset removes ui_text_size");
        EXPECT(!biome.contains(QStringLiteral("Theme/scale")), "reset removes Theme/scale");
        EXPECT(!biome.contains(QStringLiteral("Theme/text_scale")), "reset removes Theme/text_scale");
    }
    EXPECT(uiSlider->value() == 100 && autoText->isChecked() && textControl->isHidden(),
           "reset restores sliders and checkbox");
    EXPECT(!resetBtn->isEnabled(), "reset disabled again at 100%");
    EXPECT(qFuzzyCompare(fstyleloader::uiScale(), 1.0) && qFuzzyCompare(fstyleloader::textScale(), 1.0),
           "reset restores app scale to 1.0");
}

} // namespace

int main(int argc, char **argv)
{
    QTemporaryDir home;
    qputenv("DBUS_SESSION_BUS_ADDRESS", "disabled:");
    qputenv("HOME", home.path().toUtf8());
    qputenv("XDG_CONFIG_HOME", home.filePath("config").toUtf8());
    QApplication app(argc, argv);

    testStyleLoaderScaling();
    testThemePageSizeControls();
    return foresttest::finish("ui_size_test");
}
