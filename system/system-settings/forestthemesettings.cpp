// SPDX-License-Identifier: LGPL-3.0-or-later

#include "forestthemesettings.h"

#include <QAbstractButton>
#include <QHBoxLayout>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>

#include "forestbus.h"
#include "../../library/fstyleloader/fstyleloader.h"
#include "../../library/fstyleloader/toolkitsync.h"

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

class AccentSwatch : public QAbstractButton {
public:
    AccentSwatch(const QString &name, const QColor &color, QWidget *parent = nullptr)
        : QAbstractButton(parent), m_color(color)
    {
        setCheckable(true);
        setAttribute(Qt::WA_Hover);
        setFixedSize(26, 26);
        setToolTip(name);
        setAccessibleName(name);
        setCursor(Qt::PointingHandCursor);
    }

    QColor color() const { return m_color; }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const QRectF bounds(rect());
        const QRectF dot = bounds.adjusted(3.5, 3.5, -3.5, -3.5);

        if (isChecked() || underMouse() || hasFocus()) {
            QColor ring = isChecked() ? palette().color(QPalette::Text)
                                      : palette().color(QPalette::PlaceholderText);
            if (!isChecked())
                ring.setAlpha(140);
            p.setPen(QPen(ring, 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(bounds.adjusted(1.25, 1.25, -1.25, -1.25));
        }

        p.setPen(QPen(QColor(0, 0, 0, 60), 1.0));
        p.setBrush(m_color);
        p.drawEllipse(dot);

        if (isChecked()) {
            const QColor check = foresttheme::highlightedTextFor(m_color);
            p.setPen(QPen(check, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            const QPointF c = dot.center();
            const qreal r = dot.width() * 0.25;
            p.drawLine(QPointF(c.x() - r, c.y() + r * 0.05),
                       QPointF(c.x() - r * 0.2, c.y() + r * 0.8));
            p.drawLine(QPointF(c.x() - r * 0.2, c.y() + r * 0.8),
                       QPointF(c.x() + r * 1.05, c.y() - r * 0.65));
        }
    }

private:
    QColor m_color;
};

QColor themeDefaultAccent(const QString &themeName) {
    const QString dir = foresttheme::defaultDir();
    return foresttheme::accentColor(dir, foresttheme::chain(dir, themeName));
}

} // namespace

ForestThemeSettings::ForestThemeSettings(){
    settings_item = new settings_page("appearance/theme", "Theme", "preferences-desktop-color");
    settings_item->set_keywords({"style", "colors", "colour", "accent", "highlight", "dark", "light", "look", "round", "circle"});
    connect(settings_item, &settings_category::opened, this, &ForestThemeSettings::load_desktop_themes);

    settings_widget_group *theme_group = new settings_widget_group(tr("Theme"));
    forest_theme_list = new ListWidget();
    forest_theme_list->setMinimumHeight(5);
    forest_theme_list->setExclusiveCheck(true);
    forest_theme_list->setSelectionMode(QAbstractItemView::NoSelection);
    theme_group->add_child(new settings_widget("", "", forest_theme_list));
    settings_item->add_child(theme_group);

    connect(forest_theme_list, &ListWidget::itemExclusivlySelected, this, &ForestThemeSettings::set_desktop_theme);

    settings_widget_group *accent_group = new settings_widget_group(tr("Accent Color"));

    QWidget *swatch_row = new QWidget;
    QHBoxLayout *swatch_layout = new QHBoxLayout(swatch_row);
    swatch_layout->setContentsMargins(0, 0, 0, 0);
    swatch_layout->setSpacing(6);
    for (const AccentPreset &preset : kAccentPresets) {
        const QColor color(QLatin1String(preset.hex));
        AccentSwatch *swatch = new AccentSwatch(tr(preset.name), color);
        connect(swatch, &QAbstractButton::clicked, this, [this, color] { set_accent_color(color); });
        swatch_layout->addWidget(swatch);
        accent_swatches.append(swatch);
    }
    accent_group->add_child(new settings_widget(
        tr("Presets"), tr("Overrides the theme's highlight color"), swatch_row));

    QWidget *custom_row = new QWidget;
    QHBoxLayout *custom_layout = new QHBoxLayout(custom_row);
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
}

void ForestThemeSettings::load_desktop_themes(){
    const QSignalBlocker blocker(forest_theme_list);
    forest_theme_list->clear();

    QSettings settings("Forest", "Forest");
    const QString current_theme = settings.value("theme", foresttheme::defaultTheme()).toString();

    for (const foresttheme::Info &theme : foresttheme::list()) {
        QListWidgetItem *item = new QListWidgetItem;
        item->setData(Qt::UserRole, theme.id);
        item->setText(theme.name);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(theme.id == current_theme ? Qt::Checked : Qt::Unchecked);
        forest_theme_list->addItem(item);
    }

    sync_accent_ui();
}

void ForestThemeSettings::set_desktop_theme(QListWidgetItem *theme_item){
    QString new_theme = theme_item->data(Qt::UserRole).toString();
    QSettings settings("Forest", "Forest");
    settings.setValue("theme", new_theme);
    settings.sync();

    apply_theme_and_accent();
}

void ForestThemeSettings::set_accent_color(const QColor &color){
    QSettings settings("Forest", "Forest");
    const QString current_theme = settings.value("theme", foresttheme::defaultTheme()).toString();
    const QColor theme_default = themeDefaultAccent(current_theme);

    if (!color.isValid() || (theme_default.isValid() && color == theme_default))
        settings.remove("accent_color");
    else
        settings.setValue("accent_color", color.name(QColor::HexRgb));
    settings.sync();

    apply_theme_and_accent();
}

void ForestThemeSettings::apply_theme_and_accent(){
    QSettings settings("Forest", "Forest");
    const QString theme = settings.value("theme", foresttheme::defaultTheme()).toString();
    const QColor accent(settings.value("accent_color").toString());

    // Biome watches its config and restyles decorations/highlights live.
    QSettings biome_settings("Biome", "Biome");
    biome_settings.setValue("Theme/name", theme);
    if (accent.isValid())
        biome_settings.setValue("Theme/accent", accent.name(QColor::HexRgb));
    else
        biome_settings.remove("Theme/accent");
    biome_settings.sync();

    toolkitsync::applyTheme(theme, accent);

    forestbus::callAsync(forestbus::shell, QStringLiteral("loadstylesheet"));
    fstyleloader::apply("settings"); // this page runs inside forest-settings
    sync_accent_ui();
}

void ForestThemeSettings::sync_accent_ui(){
    QSettings settings("Forest", "Forest");
    const QString theme = settings.value("theme", foresttheme::defaultTheme()).toString();
    const QColor custom(settings.value("accent_color").toString());
    const QColor effective = custom.isValid() ? custom : themeDefaultAccent(theme);

    for (QAbstractButton *btn : accent_swatches) {
        const auto *swatch = static_cast<AccentSwatch*>(btn);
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
