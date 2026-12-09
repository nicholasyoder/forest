// SPDX-License-Identifier: LGPL-3.0-or-later

#include "fontsettings.h"

#include <QEvent>
#include <QFontComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <cmath>

#include "settingsrow.h"
#include "../../library/fstyleloader/toolkitsync.h"

// Re-applies its preview font after app-level QSS repolishes overwrite child widget fonts.
class FontSampleLabel : public QLabel {
public:
    using QLabel::QLabel;

    void setSampleFont(const QFont &f) {
        m_sampleFont = f;
        m_hasSampleFont = true;
        setFont(f);
    }

protected:
    void changeEvent(QEvent *event) override {
        QLabel::changeEvent(event);
        if (m_hasSampleFont && event->type() == QEvent::StyleChange && font() != m_sampleFont)
            setFont(m_sampleFont);
    }

private:
    QFont m_sampleFont;
    bool m_hasSampleFont = false;
};

namespace {

void selectFamily(QFontComboBox *combo, const QString &family)
{
    const int idx = combo->findText(family, Qt::MatchFixedString);
    if (idx >= 0)
        combo->setCurrentIndex(idx);
    else
        combo->setCurrentFont(QFont(family));
}

QFontComboBox *makeFontCombo(QFontComboBox::FontFilters filters)
{
    auto *combo = new QFontComboBox;
    combo->setFontFilters(filters);
    combo->setEditable(false);
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(18);
    return combo;
}

QSpinBox *makeSizeSpin(const QString &suffix)
{
    auto *spin = new QSpinBox;
    spin->setRange(static_cast<int>(foresttheme::kMinFontSize),
                   static_cast<int>(foresttheme::kMaxFontSize));
    spin->setSuffix(suffix);
    spin->setKeyboardTracking(false); // one write per edit, not per keystroke
    return spin;
}

QWidget *makeFontPickerRow(QFontComboBox *combo, QSpinBox *spin)
{
    auto *row = new QWidget;
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    layout->addWidget(combo, 1);
    layout->addWidget(spin);
    return row;
}

QString formatSpecLabel(const foresttheme::FontSpec &spec)
{
    const QString sizeStr = foresttheme::formatFontSize(spec.size);
    if (spec.style.isEmpty())
        return QStringLiteral("%1, %2 pt").arg(spec.family, sizeStr);
    return QStringLiteral("%1 %2, %3 pt").arg(spec.family, spec.style, sizeStr);
}

} // namespace

FontSettings::FontSettings()
{
    settings_item = new settings_page("appearance/fonts", tr("Fonts"), "preferences-desktop-font", 7);
    settings_item->set_keywords({
        "font", "fonts", "typeface", "typography", "text", "size",
        "monospace", "fixed", "terminal", "ui", "interface", "sans", "serif"
    });
    connect(settings_item, &settings_category::opened, this, &FontSettings::load_fonts);

    auto *fonts_group = new settings_widget_group(tr("Fonts"));

    ui_family_combo = makeFontCombo(QFontComboBox::ScalableFonts);
    ui_size_spin = makeSizeSpin(tr(" pt"));
    fonts_group->add_child(new settings_widget(
        tr("Interface font"),
        tr("Used for menus, buttons, window titles, and application UI"),
        makeFontPickerRow(ui_family_combo, ui_size_spin)));

    fixed_family_combo = makeFontCombo(QFontComboBox::ScalableFonts | QFontComboBox::MonospacedFonts);
    fixed_size_spin = makeSizeSpin(tr(" pt"));
    fonts_group->add_child(new settings_widget(
        tr("Monospace font"),
        tr("Used for terminals, code editors, and fixed-width text"),
        makeFontPickerRow(fixed_family_combo, fixed_size_spin)));

    reset_button = new QPushButton(tr("Reset to Defaults"));
    const QString defaultDesc = tr("%1 and %2")
        .arg(formatSpecLabel(foresttheme::defaultSystemFont()),
             formatSpecLabel(foresttheme::defaultFixedFont()));
    fonts_group->add_child(new settings_widget(tr("Default fonts"), defaultDesc, reset_button));

    settings_item->add_child(fonts_group);

    connect(ui_family_combo, &QFontComboBox::currentFontChanged, this, &FontSettings::save_ui_font);
    connect(ui_size_spin, &QSpinBox::valueChanged, this, &FontSettings::save_ui_font);
    connect(fixed_family_combo, &QFontComboBox::currentFontChanged, this, &FontSettings::save_fixed_font);
    connect(fixed_size_spin, &QSpinBox::valueChanged, this, &FontSettings::save_fixed_font);
    connect(reset_button, &QPushButton::clicked, this, &FontSettings::reset_defaults);

    auto *preview_group = new settings_widget_group(tr("Preview"));

    auto *ui_preview_box = new QWidget;
    auto *ui_preview_layout = new QVBoxLayout(ui_preview_box);
    ui_preview_layout->setContentsMargins(0, 0, 0, 0);
    ui_preview_layout->setSpacing(4);

    ui_preview_caption = new QLabel;
    ui_preview_caption->setObjectName(QStringLiteral("fontPreviewCaption"));
    ui_preview_caption->setIndent(0);
    ui_preview_heading = new FontSampleLabel(tr("The quick brown fox jumps over the lazy dog"));
    ui_preview_heading->setWordWrap(true);
    ui_preview_body = new FontSampleLabel(tr("Pack my box with five dozen liquor jugs — 0123456789"));
    ui_preview_body->setWordWrap(true);
    ui_preview_italic = new FontSampleLabel(tr("Sphinx of black quartz, judge my vow."));
    ui_preview_italic->setWordWrap(true);

    ui_preview_layout->addWidget(ui_preview_caption);
    ui_preview_layout->addSpacing(2);
    ui_preview_layout->addWidget(ui_preview_heading);
    ui_preview_layout->addWidget(ui_preview_body);
    ui_preview_layout->addWidget(ui_preview_italic);
    preview_group->add_child(new settings_widget("", "", ui_preview_box));

    auto *fixed_preview_box = new QWidget;
    auto *fixed_preview_layout = new QVBoxLayout(fixed_preview_box);
    fixed_preview_layout->setContentsMargins(0, 0, 0, 0);
    fixed_preview_layout->setSpacing(4);

    fixed_preview_caption = new QLabel;
    fixed_preview_caption->setObjectName(QStringLiteral("fontPreviewCaption"));
    fixed_preview_caption->setIndent(0);
    fixed_preview_code = new FontSampleLabel(QStringLiteral(
        "def greet(name: str, times: int = 3) -> list[str]:\n"
        "    # Build a short list of greetings\n"
        "    return [f\"Hello, {name}! (#{i + 1})\" for i in range(times)]"));
    fixed_preview_code->setWordWrap(true);

    fixed_preview_layout->addWidget(fixed_preview_caption);
    fixed_preview_layout->addSpacing(2);
    fixed_preview_layout->addWidget(fixed_preview_code);
    preview_group->add_child(new settings_widget("", "", fixed_preview_box));

    settings_item->add_child(preview_group);

    auto *note_label = new QLabel(tr(
        "Applies immediately to most apps, though some may need to be reopened."));
    note_label->setObjectName(QStringLiteral("settingsNoteLabel"));
    note_label->setWordWrap(true);
    settings_item->add_child(new settings_widget("", "", note_label, true));
}

void FontSettings::load_fonts()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    const foresttheme::FontSpec uiSpec = foresttheme::readSystemFont(settings);
    const foresttheme::FontSpec fixedSpec = foresttheme::readFixedFont(settings);

    {
        const QSignalBlocker b1(ui_family_combo);
        const QSignalBlocker b2(ui_size_spin);
        const QSignalBlocker b3(fixed_family_combo);
        const QSignalBlocker b4(fixed_size_spin);

        selectFamily(ui_family_combo, uiSpec.family);
        ui_size_spin->setValue(qRound(uiSpec.size));
        selectFamily(fixed_family_combo, fixedSpec.family);
        fixed_size_spin->setValue(qRound(fixedSpec.size));
    }

    update_preview(uiSpec, fixedSpec);
    update_reset_button(uiSpec, fixedSpec);
}

void FontSettings::save_ui_font()
{
    const foresttheme::FontSpec uiSpec{
        ui_family_combo->currentFont().family(),
        static_cast<double>(ui_size_spin->value()),
        {},
    };

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    foresttheme::writeSystemFont(settings, uiSpec);
    settings.sync();

    const foresttheme::FontSpec savedUi = foresttheme::readSystemFont(settings);
    const foresttheme::FontSpec savedFixed = foresttheme::readFixedFont(settings);
    apply_and_refresh(savedUi, savedFixed);
    settingsrow::flash(settingsrow::row_of(ui_family_combo), "saved", "true", 1000);
}

void FontSettings::save_fixed_font()
{
    const foresttheme::FontSpec fixedSpec{
        fixed_family_combo->currentFont().family(),
        static_cast<double>(fixed_size_spin->value()),
        {},
    };

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    foresttheme::writeFixedFont(settings, fixedSpec);
    settings.sync();

    const foresttheme::FontSpec savedUi = foresttheme::readSystemFont(settings);
    const foresttheme::FontSpec savedFixed = foresttheme::readFixedFont(settings);
    apply_and_refresh(savedUi, savedFixed);
    settingsrow::flash(settingsrow::row_of(fixed_family_combo), "saved", "true", 1000);
}

void FontSettings::reset_defaults()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    foresttheme::writeSystemFont(settings, foresttheme::defaultSystemFont());
    foresttheme::writeFixedFont(settings, foresttheme::defaultFixedFont());
    settings.sync();

    load_fonts();
    toolkitsync::applyFonts(foresttheme::defaultSystemFont(), foresttheme::defaultFixedFont());
    settingsrow::flash(settingsrow::row_of(reset_button), "saved", "true", 1000);
}

void FontSettings::apply_and_refresh(const foresttheme::FontSpec &uiSpec,
                                     const foresttheme::FontSpec &fixedSpec)
{
    toolkitsync::applyFonts(uiSpec, fixedSpec);
    update_preview(uiSpec, fixedSpec);
    update_reset_button(uiSpec, fixedSpec);
}

void FontSettings::update_preview(const foresttheme::FontSpec &uiSpec,
                                  const foresttheme::FontSpec &fixedSpec)
{
    ui_preview_caption->setText(tr("Interface — %1").arg(formatSpecLabel(uiSpec)));
    const QFont uiFont = foresttheme::toQFont(uiSpec, false);
    QFont uiBold = uiFont;
    uiBold.setBold(true);
    QFont uiItalic = uiFont;
    uiItalic.setItalic(true);
    ui_preview_heading->setSampleFont(uiBold);
    ui_preview_body->setSampleFont(uiFont);
    ui_preview_italic->setSampleFont(uiItalic);

    fixed_preview_caption->setText(tr("Monospace — %1").arg(formatSpecLabel(fixedSpec)));
    fixed_preview_code->setSampleFont(foresttheme::toQFont(fixedSpec, true));
}

void FontSettings::update_reset_button(const foresttheme::FontSpec &uiSpec,
                                       const foresttheme::FontSpec &fixedSpec)
{
    const bool isDefault = (uiSpec == foresttheme::defaultSystemFont())
                        && (fixedSpec == foresttheme::defaultFixedFont());
    reset_button->setEnabled(!isDefault);
}
