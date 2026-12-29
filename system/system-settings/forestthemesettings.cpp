// SPDX-License-Identifier: LGPL-3.0-or-later

#include "forestthemesettings.h"
#include "iconthemepair.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <algorithm>

#include "fstyleloader.h"
#include "settingsrow.h"
#include "themeapply.h"
#include "toolkitsync.h"
#include "undobar.h"

namespace {

struct AccentPreset {
    const char *name;
    const char *hex;
};

constexpr AccentPreset kAccentPresets[] = {
    {"Green",  "#64aa64"},
    {"Blue",   "#3584e4"},
    {"Teal",   "#2190a4"},
    {"Yellow", "#c88800"},
    {"Orange", "#ed5b00"},
    {"Red",    "#e62d42"},
    {"Pink",   "#d56199"},
    {"Purple", "#9141ac"},
    {"Slate",  "#6f8396"},
};

constexpr char kMatchIconThemeKey[] = "match_icon_theme";

QColor themeDefaultAccent(const QString &themeName)
{
    const QString dir = foresttheme::defaultDir();
    return foresttheme::accentColor(dir, foresttheme::chain(dir, themeName));
}

class AccentSwatch : public QAbstractButton {
public:
    AccentSwatch(const QString &name, const QColor &color, QWidget *parent = nullptr)
        : QAbstractButton(parent), m_color(color)
    {
        setCheckable(true);
        setAttribute(Qt::WA_Hover);
        updateSize();
        setToolTip(name);
        setAccessibleName(name);
        setCursor(Qt::PointingHandCursor);
    }

    QColor color() const { return m_color; }

protected:
    void changeEvent(QEvent *event) override {
        QAbstractButton::changeEvent(event);
        if (event->type() == QEvent::StyleChange)
            updateSize();
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const qreal s = width() / 26.0;
        const QRectF bounds(rect());
        const QRectF dot = bounds.adjusted(3.5 * s, 3.5 * s, -3.5 * s, -3.5 * s);

        if (isChecked() || underMouse() || hasFocus()) {
            QColor ring = isChecked() ? palette().color(QPalette::Text)
                                      : palette().color(QPalette::PlaceholderText);
            if (!isChecked())
                ring.setAlpha(140);
            p.setPen(QPen(ring, 1.5 * s));
            p.setBrush(Qt::NoBrush);
            const qreal inset = 1.25 * s;
            p.drawEllipse(bounds.adjusted(inset, inset, -inset, -inset));
        }

        p.setPen(QPen(QColor(0, 0, 0, 60), 1.0));
        p.setBrush(m_color);
        p.drawEllipse(dot);

        if (isChecked()) {
            const QColor check = foresttheme::highlightedTextFor(m_color);
            p.setPen(QPen(check, 1.8 * s, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const QPointF c = dot.center();
            const qreal r = dot.width() * 0.25;
            p.drawLine(QPointF(c.x() - r, c.y() + r * 0.05),
                       QPointF(c.x() - r * 0.2, c.y() + r * 0.8));
            p.drawLine(QPointF(c.x() - r * 0.2, c.y() + r * 0.8),
                       QPointF(c.x() + r * 1.05, c.y() - r * 0.65));
        }
    }

private:
    void updateSize() {
        const int sz = fstyleloader::scalePx(26);
        setFixedSize(sz, sz);
    }

    QColor m_color;
};

} // namespace

ForestThemeSettings::ForestThemeSettings()
{
    settings_item = new settings_page("appearance/theme");
    connect(settings_item, &settings_category::opened, this, &ForestThemeSettings::load_desktop_themes);

    auto *theme_group = new settings_widget_group(tr("Theme"));
    forest_theme_list = new ListWidget();
    forest_theme_list->setMinimumHeight(5);
    forest_theme_list->setExclusiveCheck(true);
    forest_theme_list->setSelectionMode(QAbstractItemView::NoSelection);
    theme_group->add_child(new settings_widget("", "", forest_theme_list));

    connect(forest_theme_list, &ListWidget::itemExclusivlySelected, this, &ForestThemeSettings::set_desktop_theme);

    auto *icon_pair_control = new QWidget;
    auto *icon_pair_layout = new QHBoxLayout(icon_pair_control);
    icon_pair_layout->setContentsMargins(0, 0, 0, 0);
    icon_pair_layout->setSpacing(10);
    icon_pair_hint_label = new QLabel;
    icon_pair_hint_label->setObjectName(QStringLiteral("themeIconPairHint"));
    match_icon_checkbox = new QCheckBox;
    icon_pair_layout->addWidget(icon_pair_hint_label);
    icon_pair_layout->addWidget(match_icon_checkbox);

    theme_group->add_child(new settings_widget(
        tr("Match icon theme to light/dark"),
        tr("Switch between dark and light icon theme variants when changing themes"),
        icon_pair_control));

    connect(match_icon_checkbox, &QCheckBox::toggled, this, &ForestThemeSettings::set_match_icon_theme);
    settings_item->add_child(theme_group);

    auto *accent_group = new settings_widget_group(tr("Accent Color"));

    auto *swatch_row = new QWidget;
    auto *swatch_layout = new QHBoxLayout(swatch_row);
    swatch_layout->setContentsMargins(0, 0, 0, 0);
    swatch_layout->setSpacing(6);
    for (const AccentPreset &preset : kAccentPresets) {
        const QColor color(QLatin1String(preset.hex));
        auto *swatch = new AccentSwatch(tr(preset.name), color);
        connect(swatch, &QAbstractButton::clicked, this, [this, color] { set_accent_color(color); });
        swatch_layout->addWidget(swatch);
        accent_swatches.append(swatch);
    }
    accent_group->add_child(new settings_widget(
        tr("Presets"), tr("Overrides the theme's highlight color"), swatch_row));

    auto *custom_row = new QWidget;
    auto *custom_layout = new QHBoxLayout(custom_row);
    custom_layout->setContentsMargins(0, 0, 0, 0);
    custom_layout->setSpacing(8);
    accent_color_button = new ColorButton;
    accent_color_button->setAlphaEnabled(false);
    reset_accent_button = new QPushButton(tr("Reset"));
    reset_accent_button->setToolTip(tr("Use the theme's default highlight color"));
    custom_layout->addWidget(accent_color_button);
    custom_layout->addWidget(reset_accent_button);
    accent_group->add_child(new settings_widget(tr("Custom Color"), "", custom_row));

    connect(accent_color_button, &ColorButton::colorChanged, this, &ForestThemeSettings::set_accent_color);
    connect(reset_accent_button, &QPushButton::clicked, this, [this] { set_accent_color(QColor()); });

    settings_item->add_child(accent_group);

    auto *size_group = new settings_widget_group(tr("Size"));

    auto *ui_size_row = new QWidget;
    auto *ui_size_layout = new QHBoxLayout(ui_size_row);
    ui_size_layout->setContentsMargins(0, 0, 0, 0);
    ui_size_layout->setSpacing(8);
    ui_size_slider = new SizeSlider(QStringLiteral("uiSizeSlider"), QStringLiteral("uiSizeValue"));
    ui_size_slider->setObjectName(QStringLiteral("uiSizeControl"));
    reset_ui_size_button = new QPushButton(tr("Reset"));
    reset_ui_size_button->setObjectName(QStringLiteral("uiSizeResetButton"));
    reset_ui_size_button->setToolTip(tr("Reset UI and text size to 100%"));
    ui_size_layout->addWidget(ui_size_slider, 1);
    ui_size_layout->addWidget(reset_ui_size_button);
    size_group->add_child(new settings_widget(
        tr("UI size"),
        tr("Forest UI and window frames"),
        ui_size_row));

    ui_auto_text_size = new QCheckBox;
    ui_auto_text_size->setObjectName(QStringLiteral("uiAutoTextSize"));
    size_group->add_child(new settings_widget(
        tr("Automatic text size"), tr("Follows the UI size"), ui_auto_text_size));

    ui_text_size_slider = new SizeSlider(QStringLiteral("uiTextSizeSlider"), QStringLiteral("uiTextSizeValue"));
    ui_text_size_slider->setObjectName(QStringLiteral("uiTextSizeControl"));
    size_group->add_child(new settings_widget(
        tr("Text size"),
        tr("Relative to the Fonts page"),
        ui_text_size_slider));

    connect(ui_size_slider, &SizeSlider::liveChanged, this, [this](int percent) {
        set_ui_size(percent, false);
    });
    connect(ui_size_slider, &SizeSlider::committed, this, [this](int percent) {
        set_ui_size(percent, true);
    });
    connect(ui_auto_text_size, &QCheckBox::toggled, this, &ForestThemeSettings::set_auto_text_size);
    connect(ui_text_size_slider, &SizeSlider::liveChanged, this, [this](int percent) {
        set_ui_text_size(percent, false);
    });
    connect(ui_text_size_slider, &SizeSlider::committed, this, [this](int percent) {
        set_ui_text_size(percent, true);
    });
    connect(reset_ui_size_button, &QPushButton::clicked, this, &ForestThemeSettings::reset_ui_size);

    settings_item->add_child(size_group);

    auto *size_note = new QLabel(tr(
        "UI size only scales Forest's interface and window decorations, not other apps. "
        "To scale everything, use Display Configuration → Scale."));
    size_note->setObjectName(QStringLiteral("settingsNoteLabel"));
    size_note->setWordWrap(true);
    settings_item->add_child(new settings_widget("", "", size_note, true));

    undo_bar = new UndoBar;
    connect(undo_bar, &UndoBar::undoRequested, this, &ForestThemeSettings::undo_last_change);
    settings_item->add_child(new settings_widget("", "", undo_bar, true));

    sync_ui_size_ui();
}

void ForestThemeSettings::load_desktop_themes()
{
    undo_snapshot.valid = false;
    undo_bar->dismiss();

    const QSignalBlocker blocker(forest_theme_list);
    forest_theme_list->clear();

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    const QString current_theme = settings.value(
        QStringLiteral("theme"), foresttheme::defaultTheme()).toString();

    for (const foresttheme::Info &theme : foresttheme::list()) {
        auto *item = new QListWidgetItem;
        item->setData(Qt::UserRole, theme.id);
        item->setText(theme.name);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(theme.id == current_theme ? Qt::Checked : Qt::Unchecked);
        forest_theme_list->addItem(item);
    }

    sync_accent_ui();
    sync_icon_pairing_ui();
    sync_ui_size_ui();
}

QString ForestThemeSettings::theme_display_name(const QString &theme_id) const
{
    for (int i = 0; i < forest_theme_list->count(); ++i) {
        QListWidgetItem *item = forest_theme_list->item(i);
        if (item->data(Qt::UserRole).toString() == theme_id)
            return item->text();
    }
    return theme_id;
}

void ForestThemeSettings::set_desktop_theme(QListWidgetItem *theme_item)
{
    const QString new_theme = theme_item->data(Qt::UserRole).toString();
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));

    UndoSnapshot before;
    before.valid = true;
    before.theme = settings.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
    if (new_theme == before.theme)
        return;
    before.hadIconTheme = settings.contains(QStringLiteral("icon_theme"));
    before.iconTheme = settings.value(QStringLiteral("icon_theme"), foresttheme::defaultIconTheme()).toString();

    const QString dir = foresttheme::defaultDir();
    const Qt::ColorScheme oldScheme = foresttheme::colorScheme(dir, foresttheme::chain(dir, before.theme));
    const Qt::ColorScheme newScheme = foresttheme::colorScheme(dir, foresttheme::chain(dir, new_theme));

    settings.setValue(QStringLiteral("theme"), new_theme);

    QString pairedIcon;
    const bool pairIcons = settings.value(QLatin1String(kMatchIconThemeKey), true).toBool();
    if (pairIcons
        && oldScheme != Qt::ColorScheme::Unknown
        && newScheme != Qt::ColorScheme::Unknown
        && oldScheme != newScheme) {
        const auto installed = iconthemepair::discoverThemes();
        const QString resolved = iconthemepair::resolveVariant(
            before.iconTheme, newScheme == Qt::ColorScheme::Dark, installed);
        if (resolved != before.iconTheme) {
            settings.setValue(QStringLiteral("icon_theme"), resolved);
            pairedIcon = resolved;
            before.restoreIconTheme = true;
        }
    }
    settings.sync();

    if (!pairedIcon.isEmpty())
        toolkitsync::applyIconTheme(pairedIcon);

    apply_theme_and_accent();

    undo_snapshot = std::move(before);
    const QString display = theme_display_name(new_theme);
    const QString msg = pairedIcon.isEmpty()
        ? tr("Switched to %1").arg(display)
        : tr("Switched to %1 · Icons: %2").arg(display, pairedIcon);
    undo_bar->showMessage(msg);
}

void ForestThemeSettings::set_accent_color(const QColor &color)
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    const QString theme = settings.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
    const QColor theme_default = themeDefaultAccent(theme);
    const bool resetToDefault = !color.isValid() || (theme_default.isValid() && color == theme_default);

    const QColor existing(settings.value(QStringLiteral("accent_color")).toString());
    const QString oldStored = existing.isValid() ? existing.name(QColor::HexRgb) : QString();
    const QString newStored = resetToDefault ? QString() : color.name(QColor::HexRgb);
    if (oldStored == newStored)
        return;

    if (resetToDefault)
        settings.remove(QStringLiteral("accent_color"));
    else
        settings.setValue(QStringLiteral("accent_color"), newStored);
    settings.sync();

    apply_theme_and_accent();
}

void ForestThemeSettings::set_match_icon_theme(bool enabled)
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    settings.setValue(QLatin1String(kMatchIconThemeKey), enabled);

    if (enabled) {
        const QString theme = settings.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
        const QString currentIcon = settings.value(
            QStringLiteral("icon_theme"), foresttheme::defaultIconTheme()).toString();
        const QString dir = foresttheme::defaultDir();
        const Qt::ColorScheme scheme = foresttheme::colorScheme(dir, foresttheme::chain(dir, theme));
        if (scheme != Qt::ColorScheme::Unknown) {
            const auto installed = iconthemepair::discoverThemes();
            const QString resolved = iconthemepair::resolveVariant(
                currentIcon, scheme == Qt::ColorScheme::Dark, installed);
            if (resolved != currentIcon) {
                settings.setValue(QStringLiteral("icon_theme"), resolved);
                settings.sync();
                toolkitsync::applyIconTheme(resolved);
                sync_icon_pairing_ui();
                return;
            }
        }
    }

    settings.sync();
    sync_icon_pairing_ui();
}

void ForestThemeSettings::undo_last_change()
{
    if (!undo_snapshot.valid)
        return;

    const UndoSnapshot restore = undo_snapshot;
    undo_snapshot.valid = false;

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    settings.setValue(QStringLiteral("theme"), restore.theme);

    QString iconToApply;
    if (restore.restoreIconTheme) {
        const QString currentIcon = settings.value(
            QStringLiteral("icon_theme"), foresttheme::defaultIconTheme()).toString();
        if (restore.hadIconTheme)
            settings.setValue(QStringLiteral("icon_theme"), restore.iconTheme);
        else
            settings.remove(QStringLiteral("icon_theme"));
        const QString restoredIcon = restore.hadIconTheme ? restore.iconTheme : foresttheme::defaultIconTheme();
        if (restoredIcon != currentIcon)
            iconToApply = restoredIcon;
    }
    settings.sync();

    if (!iconToApply.isEmpty())
        toolkitsync::applyIconTheme(iconToApply);

    apply_theme_and_accent();
}

void ForestThemeSettings::set_ui_size(int percent, bool commit)
{
    const int clamped = std::clamp(percent, foresttheme::kMinUiSize, foresttheme::kMaxUiSize);
    if (ui_auto_text_size->isChecked())
        ui_text_size_slider->setValue(clamped);

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    if (clamped == foresttheme::kDefaultUiSize)
        settings.remove(QLatin1String(foresttheme::kUiSizeKey));
    else
        settings.setValue(QLatin1String(foresttheme::kUiSizeKey), clamped);
    settings.sync();

    apply_ui_size(/*apply_self=*/commit, commit ? ui_size_slider : nullptr);
}

void ForestThemeSettings::set_auto_text_size(bool autoText)
{
    ui_text_size_slider->setVisible(!autoText);
    const int uiPercent = ui_size_slider->value();
    ui_text_size_slider->setValue(uiPercent);

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    if (autoText)
        settings.remove(QLatin1String(foresttheme::kUiTextSizeKey));
    else
        settings.setValue(QLatin1String(foresttheme::kUiTextSizeKey), uiPercent);
    settings.sync();

    apply_ui_size(/*apply_self=*/true, ui_auto_text_size);
}

void ForestThemeSettings::set_ui_text_size(int percent, bool commit)
{
    const int clamped = std::clamp(percent, foresttheme::kMinUiSize, foresttheme::kMaxUiSize);

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    settings.setValue(QLatin1String(foresttheme::kUiTextSizeKey), clamped);
    settings.sync();

    apply_ui_size(/*apply_self=*/commit, commit ? ui_text_size_slider : nullptr);
}

void ForestThemeSettings::reset_ui_size()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    settings.remove(QLatin1String(foresttheme::kUiSizeKey));
    settings.remove(QLatin1String(foresttheme::kUiTextSizeKey));
    settings.sync();

    sync_ui_size_ui();
    apply_ui_size(/*apply_self=*/true, reset_ui_size_button);
}

void ForestThemeSettings::apply_ui_size(bool apply_self, QWidget *flash_row)
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    settings.sync();
    const bool ok = settings.status() == QSettings::NoError;
    const std::optional<int> storedUi = foresttheme::readUiSizePercent(
        settings, QLatin1String(foresttheme::kUiSizeKey));
    const std::optional<int> storedText = foresttheme::readUiSizePercent(
        settings, QLatin1String(foresttheme::kUiTextSizeKey));

    reset_ui_size_button->setEnabled(
        (storedUi && *storedUi != foresttheme::kDefaultUiSize) || storedText.has_value());

    // Defer rescaling our own window until commit so dragging the slider doesn't move it under the cursor.
    themeapply::applyUiSize(apply_self);
    if (flash_row)
        settingsrow::flash(settingsrow::row_of(flash_row), "saved", ok ? "true" : "error", ok ? 1000 : 3000);
}

void ForestThemeSettings::sync_ui_size_ui()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    settings.sync();
    const std::optional<int> storedUi = foresttheme::readUiSizePercent(
        settings, QLatin1String(foresttheme::kUiSizeKey));
    const std::optional<int> storedText = foresttheme::readUiSizePercent(
        settings, QLatin1String(foresttheme::kUiTextSizeKey));
    const foresttheme::UiScale scale = foresttheme::readUiScale(settings);
    const bool autoText = !storedText.has_value();

    const QSignalBlocker b1(ui_size_slider);
    const QSignalBlocker b2(ui_auto_text_size);
    const QSignalBlocker b3(ui_text_size_slider);

    ui_size_slider->setValue(scale.uiPercent);
    ui_auto_text_size->setChecked(autoText);
    ui_text_size_slider->setValue(scale.textPercent);
    ui_text_size_slider->setVisible(!autoText);
    reset_ui_size_button->setEnabled(
        (storedUi && *storedUi != foresttheme::kDefaultUiSize) || storedText.has_value());
}

void ForestThemeSettings::apply_theme_and_accent()
{
    themeapply::applyThemeAndAccent(/*applySelf=*/true);
    sync_theme_list();
    sync_accent_ui();
    sync_icon_pairing_ui();
    sync_ui_size_ui();
}

void ForestThemeSettings::sync_theme_list()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    const QString current_theme = settings.value(
        QStringLiteral("theme"), foresttheme::defaultTheme()).toString();

    const QSignalBlocker blocker(forest_theme_list);
    for (int i = 0; i < forest_theme_list->count(); ++i) {
        QListWidgetItem *item = forest_theme_list->item(i);
        item->setCheckState(item->data(Qt::UserRole).toString() == current_theme ? Qt::Checked : Qt::Unchecked);
    }
}

void ForestThemeSettings::sync_accent_ui()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    const QString theme = settings.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
    const QColor custom(settings.value(QStringLiteral("accent_color")).toString());
    const QColor effective = custom.isValid() ? custom : themeDefaultAccent(theme);

    for (QAbstractButton *btn : accent_swatches) {
        const auto *swatch = static_cast<AccentSwatch *>(btn);
        const QSignalBlocker blocker(btn);
        btn->setChecked(effective.isValid() && swatch->color() == effective);
        btn->update();
    }

    if (effective.isValid()) {
        const QSignalBlocker blocker(accent_color_button);
        accent_color_button->setColor(effective);
    }
    reset_accent_button->setEnabled(custom.isValid());
}

void ForestThemeSettings::sync_icon_pairing_ui()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    const bool enabled = settings.value(QLatin1String(kMatchIconThemeKey), true).toBool();
    const QString currentIcon = settings.value(
        QStringLiteral("icon_theme"), foresttheme::defaultIconTheme()).toString();

    {
        const QSignalBlocker blocker(match_icon_checkbox);
        match_icon_checkbox->setChecked(enabled);
    }

    const auto installed = iconthemepair::discoverThemes();
    const iconthemepair::PairInfo pair = iconthemepair::describePair(currentIcon, installed);
    if (pair.hasPair()) {
        icon_pair_hint_label->setText(QStringLiteral("%1 / %2").arg(pair.lightVariant, pair.darkVariant));
        icon_pair_hint_label->setToolTip(
            tr("Light theme uses %1; dark theme uses %2").arg(pair.lightVariant, pair.darkVariant));
    } else {
        icon_pair_hint_label->setText(tr("No pair for %1").arg(currentIcon));
        icon_pair_hint_label->setToolTip(
            tr("No matching dark/light icon variant installed for %1").arg(currentIcon));
    }
}
