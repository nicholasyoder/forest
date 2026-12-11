// SPDX-License-Identifier: LGPL-3.0-or-later

#include "forestthemesettings.h"
#include "iconthemepair.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QElapsedTimer>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QTimer>
#include <QToolButton>
#include <algorithm>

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

constexpr int kUndoDurationMs = 8000;
constexpr int kUndoTickMs = 40;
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

} // namespace

class ThemeUndoBar : public QFrame {
    Q_OBJECT
public:
    explicit ThemeUndoBar(QWidget *parent = nullptr)
        : QFrame(parent)
    {
        setObjectName(QStringLiteral("themeUndoBar"));
        setAttribute(Qt::WA_Hover);

        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(12, 8, 10, 11); // extra bottom margin for countdown strip
        layout->setSpacing(8);

        m_label = new QLabel(this);
        m_label->setObjectName(QStringLiteral("themeUndoLabel"));
        m_label->setWordWrap(true);
        layout->addWidget(m_label, 1);

        m_undoButton = new QPushButton(tr("&Undo"), this);
        m_undoButton->setObjectName(QStringLiteral("themeUndoButton"));
        m_undoButton->setCursor(Qt::PointingHandCursor);
        m_undoButton->installEventFilter(this);
        layout->addWidget(m_undoButton);

        m_dismissButton = new QToolButton(this);
        m_dismissButton->setObjectName(QStringLiteral("themeUndoDismissButton"));
        m_dismissButton->setAutoRaise(true);
        m_dismissButton->setCursor(Qt::PointingHandCursor);
        m_dismissButton->setToolTip(tr("Dismiss"));
        m_dismissButton->setAccessibleName(tr("Dismiss"));
        m_dismissButton->installEventFilter(this);
        updateDismissIcon();
        layout->addWidget(m_dismissButton);

        m_tickTimer = new QTimer(this);
        m_tickTimer->setInterval(kUndoTickMs);
        connect(m_tickTimer, &QTimer::timeout, this, &ThemeUndoBar::onTick);
        connect(m_undoButton, &QPushButton::clicked, this, [this] {
            dismiss();
            emit undoRequested();
        });
        connect(m_dismissButton, &QToolButton::clicked, this, &ThemeUndoBar::dismiss);

        hide();
    }

    void showMessage(const QString &text) {
        m_label->setText(text);
        m_remainingMs = kUndoDurationMs;
        m_hovered = underMouse();
        m_focusInside = hasChildFocus();
        show();
        m_stepTimer.start();
        if (isPaused())
            m_tickTimer->stop();
        else
            m_tickTimer->start();
        update();
    }

    void dismiss() {
        m_tickTimer->stop();
        m_remainingMs = 0;
        hide();
    }

signals:
    void undoRequested();

protected:
    void enterEvent(QEnterEvent *event) override {
        QFrame::enterEvent(event);
        m_hovered = true;
        updatePauseState();
    }

    void leaveEvent(QEvent *event) override {
        QFrame::leaveEvent(event);
        m_hovered = false;
        updatePauseState();
    }

    void hideEvent(QHideEvent *event) override {
        m_tickTimer->stop();
        QFrame::hideEvent(event);
    }

    void changeEvent(QEvent *event) override {
        QFrame::changeEvent(event);
        if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
            updateDismissIcon();
    }

    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched == m_undoButton || watched == m_dismissButton) {
            if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut) {
                QTimer::singleShot(0, this, [this] {
                    m_focusInside = hasChildFocus();
                    updatePauseState();
                });
            }
        }
        return QFrame::eventFilter(watched, event);
    }

    void paintEvent(QPaintEvent *event) override {
        QFrame::paintEvent(event);
        if (m_remainingMs <= 0)
            return;

        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);

        const qreal fraction = std::clamp(qreal(m_remainingMs) / qreal(kUndoDurationMs), 0.0, 1.0);
        constexpr qreal kInset = 10.0;
        const QRectF track(kInset, height() - 5.0, std::max<qreal>(0.0, width() - kInset * 2.0), 3.0);
        const QRectF fill(track.left(), track.top(), track.width() * fraction, track.height());

        QColor trackColor = palette().color(QPalette::Mid);
        trackColor.setAlpha(90);
        p.setPen(Qt::NoPen);
        p.setBrush(trackColor);
        p.drawRoundedRect(track, 1.5, 1.5);

        QColor barColor = palette().color(QPalette::Highlight);
        barColor.setAlpha(isPaused() ? 130 : 230);
        p.setBrush(barColor);
        p.drawRoundedRect(fill, 1.5, 1.5);
    }

private:
    bool isPaused() const { return m_hovered || m_focusInside; }

    bool hasChildFocus() const {
        QWidget *fw = QApplication::focusWidget();
        return fw && (fw == this || isAncestorOf(fw));
    }

    void updateDismissIcon() {
        const QIcon icon = QIcon::fromTheme(QStringLiteral("window-close"));
        if (!icon.isNull()) {
            m_dismissButton->setIcon(icon);
            m_dismissButton->setText({});
        } else {
            m_dismissButton->setIcon({});
            m_dismissButton->setText(QStringLiteral("×"));
        }
    }

    void updatePauseState() {
        if (!isVisible() || m_remainingMs <= 0)
            return;
        if (isPaused()) {
            if (m_tickTimer->isActive()) {
                m_remainingMs = std::max(1, m_remainingMs - static_cast<int>(m_stepTimer.elapsed()));
                m_tickTimer->stop();
            }
        } else if (!m_tickTimer->isActive()) {
            m_stepTimer.restart();
            m_tickTimer->start();
        }
        update();
    }

    void onTick() {
        m_remainingMs -= static_cast<int>(m_stepTimer.restart());
        if (m_remainingMs <= 0) {
            dismiss();
            return;
        }
        update();
    }

    QLabel *m_label = nullptr;
    QPushButton *m_undoButton = nullptr;
    QToolButton *m_dismissButton = nullptr;
    QTimer *m_tickTimer = nullptr;
    QElapsedTimer m_stepTimer;
    int m_remainingMs = 0;
    bool m_hovered = false;
    bool m_focusInside = false;
};

ForestThemeSettings::ForestThemeSettings()
{
    settings_item = new settings_page("appearance/theme", "Theme", "preferences-desktop-color");
    settings_item->set_keywords({
        "style", "colors", "colour", "accent", "highlight", "dark", "light",
        "look", "round", "circle", "icons", "icon", "undo"
    });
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

    undo_bar = new ThemeUndoBar;
    connect(undo_bar, &ThemeUndoBar::undoRequested, this, &ForestThemeSettings::undo_last_change);
    settings_item->add_child(new settings_widget("", "", undo_bar, true));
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
}

ForestThemeSettings::UndoSnapshot ForestThemeSettings::capture_snapshot() const
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    UndoSnapshot snap;
    snap.valid = true;
    snap.theme = settings.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
    snap.hasAccent = settings.contains(QStringLiteral("accent_color"));
    snap.accent = QColor(settings.value(QStringLiteral("accent_color")).toString());
    snap.hasIconTheme = settings.contains(QStringLiteral("icon_theme"));
    snap.iconTheme = settings.value(QStringLiteral("icon_theme"), foresttheme::defaultIconTheme()).toString();
    return snap;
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
    const UndoSnapshot before = capture_snapshot();
    if (new_theme == before.theme)
        return;

    const QString dir = foresttheme::defaultDir();
    const Qt::ColorScheme oldScheme = foresttheme::colorScheme(dir, foresttheme::chain(dir, before.theme));
    const Qt::ColorScheme newScheme = foresttheme::colorScheme(dir, foresttheme::chain(dir, new_theme));

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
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
        }
    }
    settings.sync();

    if (!pairedIcon.isEmpty())
        toolkitsync::applyIconTheme(pairedIcon);

    apply_theme_and_accent();

    undo_snapshot = before;
    const QString display = theme_display_name(new_theme);
    const QString msg = pairedIcon.isEmpty()
        ? tr("Switched to %1").arg(display)
        : tr("Switched to %1 · Icons: %2").arg(display, pairedIcon);
    undo_bar->showMessage(msg);
}

void ForestThemeSettings::set_accent_color(const QColor &color)
{
    const UndoSnapshot before = capture_snapshot();
    const QColor theme_default = themeDefaultAccent(before.theme);
    const bool resetToDefault = !color.isValid() || (theme_default.isValid() && color == theme_default);

    const QString oldStored = before.hasAccent && before.accent.isValid()
        ? before.accent.name(QColor::HexRgb) : QString();
    const QString newStored = resetToDefault ? QString() : color.name(QColor::HexRgb);
    if (oldStored == newStored)
        return;

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    if (resetToDefault)
        settings.remove(QStringLiteral("accent_color"));
    else
        settings.setValue(QStringLiteral("accent_color"), newStored);
    settings.sync();

    apply_theme_and_accent();

    undo_snapshot = before;
    undo_bar->showMessage(resetToDefault
        ? tr("Accent color reset to theme default")
        : tr("Accent color updated"));
}

void ForestThemeSettings::set_match_icon_theme(bool enabled)
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    settings.setValue(QLatin1String(kMatchIconThemeKey), enabled);

    if (enabled) {
        const UndoSnapshot before = capture_snapshot();
        const QString dir = foresttheme::defaultDir();
        const Qt::ColorScheme scheme = foresttheme::colorScheme(dir, foresttheme::chain(dir, before.theme));
        if (scheme != Qt::ColorScheme::Unknown) {
            const auto installed = iconthemepair::discoverThemes();
            const QString resolved = iconthemepair::resolveVariant(
                before.iconTheme, scheme == Qt::ColorScheme::Dark, installed);
            if (resolved != before.iconTheme) {
                settings.setValue(QStringLiteral("icon_theme"), resolved);
                settings.sync();
                toolkitsync::applyIconTheme(resolved);
                undo_snapshot = before;
                undo_bar->showMessage(tr("Icon theme switched to %1").arg(resolved));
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
    const QString currentIcon = settings.value(
        QStringLiteral("icon_theme"), foresttheme::defaultIconTheme()).toString();

    settings.setValue(QStringLiteral("theme"), restore.theme);
    if (restore.hasAccent && restore.accent.isValid())
        settings.setValue(QStringLiteral("accent_color"), restore.accent.name(QColor::HexRgb));
    else
        settings.remove(QStringLiteral("accent_color"));

    if (restore.hasIconTheme)
        settings.setValue(QStringLiteral("icon_theme"), restore.iconTheme);
    else
        settings.remove(QStringLiteral("icon_theme"));
    settings.sync();

    const QString restoredIcon = restore.hasIconTheme ? restore.iconTheme : foresttheme::defaultIconTheme();
    if (restoredIcon != currentIcon)
        toolkitsync::applyIconTheme(restoredIcon);

    apply_theme_and_accent();
}

void ForestThemeSettings::apply_theme_and_accent()
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    const QString theme = settings.value(QStringLiteral("theme"), foresttheme::defaultTheme()).toString();
    const QColor accent(settings.value(QStringLiteral("accent_color")).toString());

    // Biome watches its config and restyles decorations/highlights live.
    QSettings biome_settings(QStringLiteral("Biome"), QStringLiteral("Biome"));
    biome_settings.setValue(QStringLiteral("Theme/name"), theme);
    if (accent.isValid())
        biome_settings.setValue(QStringLiteral("Theme/accent"), accent.name(QColor::HexRgb));
    else
        biome_settings.remove(QStringLiteral("Theme/accent"));
    biome_settings.sync();

    toolkitsync::applyTheme(theme, accent);

    forestbus::callAsync(forestbus::shell, QStringLiteral("loadstylesheet"));
    fstyleloader::apply(QStringLiteral("settings")); // this page runs inside forest-settings
    sync_theme_list();
    sync_accent_ui();
    sync_icon_pairing_ui();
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

#include "forestthemesettings.moc"
