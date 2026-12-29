// SPDX-License-Identifier: LGPL-3.0-or-later

#include "desktopprofilessettings.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHelpEvent>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPersistentModelIndex>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleOptionToolButton>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>
#include <algorithm>

#include "fstyleloader.h"
#include "settingsrow.h"
#include "undobar.h"

namespace {

enum PresetRoles {
    PresetIdRole = Qt::UserRole,
    DescriptionRole = Qt::UserRole + 1,
    TooltipRole = Qt::UserRole + 2,
    TagTextRole = Qt::UserRole + 3,
    IsCurrentUnsavedRole = Qt::UserRole + 4,
    CanRenameRole = Qt::UserRole + 5,
    CanDeleteRole = Qt::UserRole + 6,
    CanSaveRole = Qt::UserRole + 7,
    CanUpdateRole = Qt::UserRole + 8,
    UpdateTargetNameRole = Qt::UserRole + 9,
};

constexpr int kButtonGap = 4;

QString previousSetupDescription()
{
    return QObject::tr("Automatic backup of all preset settings from before your last switch");
}

QString presetSummaryText(const desktopprofiles::ProfileInfo &info)
{
    QStringList parts;
    if (info.includesTheme && !info.theme.isEmpty())
        parts.append(info.theme);
    if (info.includesPanels && info.panelCount > 0)
        parts.append(info.panelCount == 1 ? QObject::tr("1 panel")
                                          : QObject::tr("%1 panels").arg(info.panelCount));
    if (info.includesAccent)
        parts.append(QObject::tr("Accent"));
    if (info.includesIconTheme)
        parts.append(QObject::tr("Icons"));
    if (info.includesUiSize)
        parts.append(QObject::tr("UI size"));
    if (info.includesFonts)
        parts.append(QObject::tr("Fonts"));
    if (info.includesWallpaper)
        parts.append(QObject::tr("Wallpaper"));
    return parts.join(QStringLiteral(" · "));
}

QString presetSubtitle(const desktopprofiles::ProfileInfo &info)
{
    if (info.isPrevious)
        return previousSetupDescription();
    if (!info.description.isEmpty())
        return info.description;
    return presetSummaryText(info);
}

QString presetTooltip(const desktopprofiles::ProfileInfo &info)
{
    if (info.isPrevious)
        return previousSetupDescription();
    const QString summary = presetSummaryText(info);
    if (info.description.isEmpty())
        return summary;
    if (summary.isEmpty())
        return info.description;
    return info.description + QLatin1Char('\n') + summary;
}

} // namespace

// Radio circle on the left (only clicking it activates a preset), title + description in the
// middle, and inline icon buttons on the right (matching #appletSettingsButton in Panel Settings).
class PresetItemDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit PresetItemDelegate(QAbstractItemView *view)
        : QStyledItemDelegate(view), m_view(view)
    {
        m_saveIcon = QIcon::fromTheme(QStringLiteral("document-save"));
        m_saveAsIcon = QIcon::fromTheme(QStringLiteral("document-save-as"), m_saveIcon);
        m_renameIcon = QIcon::fromTheme(QStringLiteral("edit-rename"),
                                        QIcon::fromTheme(QStringLiteral("document-edit")));
        m_deleteIcon = QIcon::fromTheme(QStringLiteral("edit-delete"),
                                        QIcon::fromTheme(QStringLiteral("list-remove")));

        // Never shown: lets the app style (and QSS #appletSettingsButton) paint the inline buttons.
        m_styleSource = new QToolButton(view->viewport());
        m_styleSource->setObjectName(QStringLiteral("appletSettingsButton"));
        m_styleSource->setIcon(m_renameIcon);
        m_styleSource->hide();

        view->viewport()->setMouseTracking(true);
        view->viewport()->installEventFilter(this);
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        Q_UNUSED(index);
        const QFontMetrics titleFm(option.font);
        const QFontMetrics descFm(descriptionFont(option.font));
        const int gap = fstyleloader::scalePx(2);
        const int vpad = fstyleloader::scalePx(12);
        const int textHeight = titleFm.height() + gap + descFm.height() + vpad;
        const int minHeight = buttonSize().height() + fstyleloader::scalePx(8);
        return QSize(0, std::max(textHeight, minHeight));
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        opt.state &= ~(QStyle::State_Selected | QStyle::State_HasFocus);

        const QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
        const QRect indRect = style->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &opt, opt.widget);
        const QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, opt.widget);

        // Draw background, border, and circular ::indicator without default single-line text.
        opt.text.clear();
        opt.features &= ~QStyleOptionViewItem::HasDisplay;
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);

        if (opt.checkState == Qt::Checked && indRect.isValid()) {
            ListWidget::paintCheckmark(painter, indRect, opt.palette,
                                       opt.state & QStyle::State_Enabled);
        }

        const QList<Action> rowActions = actions(index);
        int rightLimit = option.rect.right() - fstyleloader::scalePx(8);
        for (int i = 0; i < rowActions.size(); ++i) {
            const Action action = rowActions.at(i);
            const QRect rect = buttonRect(option.rect, i);
            drawButton(painter, rect, actionIcon(action, index),
                       m_hoveredRow == index && m_hoveredAction == action,
                       m_pressedRow == index && m_pressedAction == action);
            rightLimit = std::min(rightLimit, rect.left() - fstyleloader::scalePx(8));
        }

        const int textLeft = indRect.isValid()
            ? std::max(textRect.left(), indRect.right() + fstyleloader::scalePx(12))
            : (textRect.isValid() ? textRect.left() : option.rect.left() + fstyleloader::scalePx(8));
        const int textWidth = std::max(0, rightLimit - textLeft);
        if (textWidth <= 0)
            return;

        const QFont titleFont = option.font;
        const QFont descFont = descriptionFont(option.font);
        const QFontMetrics titleFm(titleFont);
        const QFontMetrics descFm(descFont);
        const int gap = fstyleloader::scalePx(2);

        const QString title = index.data(Qt::DisplayRole).toString();
        const QString tag = index.data(TagTextRole).toString();
        const QString desc = index.data(DescriptionRole).toString();

        const int totalH = desc.isEmpty()
            ? titleFm.height()
            : (titleFm.height() + gap + descFm.height());
        const int topY = option.rect.top() + (option.rect.height() - totalH) / 2;

        painter->save();
        painter->setFont(titleFont);
        const int tagWidth = tag.isEmpty() ? 0 : titleFm.horizontalAdvance(tag);
        const int availTitleW = std::max(0, textWidth - tagWidth);
        const QString elidedTitle = titleFm.elidedText(title, Qt::ElideRight, availTitleW);
        const QRect titleRect(textLeft, topY, availTitleW, titleFm.height());
        painter->setPen(opt.palette.color(QPalette::Text));
        painter->drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, elidedTitle);

        if (!tag.isEmpty()) {
            const int titleW = titleFm.horizontalAdvance(elidedTitle);
            const QRect tagRect(textLeft + titleW, topY, textWidth - titleW, titleFm.height());
            painter->setPen(opt.palette.color(QPalette::PlaceholderText));
            painter->drawText(tagRect, Qt::AlignLeft | Qt::AlignVCenter, tag);
        }

        if (!desc.isEmpty()) {
            painter->setFont(descFont);
            painter->setPen(opt.palette.color(QPalette::PlaceholderText));
            const QString elidedDesc = descFm.elidedText(desc, Qt::ElideRight, textWidth);
            const QRect descRect(textLeft, topY + titleFm.height() + gap, textWidth, descFm.height());
            painter->drawText(descRect, Qt::AlignLeft | Qt::AlignVCenter, elidedDesc);
        }
        painter->restore();
    }

    bool editorEvent(QEvent *event, QAbstractItemModel *model,
                     const QStyleOptionViewItem &option, const QModelIndex &index) override
    {
        Q_UNUSED(model);
        if (event->type() == QEvent::MouseButtonPress) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                const QPoint pos = me->position().toPoint();
                const Action hit = hitTest(index, option.rect, pos);
                if (hit != Action::None) {
                    m_clickRow = index;
                    m_clickAction = hit;
                    m_clickRadio = false;
                    return true;
                }
                if (!index.data(IsCurrentUnsavedRole).toBool() && indicatorHitRect(option, index).contains(pos)) {
                    m_clickRow = index;
                    m_clickAction = Action::None;
                    m_clickRadio = true;
                    return true;
                }
                m_clickRow = QPersistentModelIndex();
                m_clickAction = Action::None;
                m_clickRadio = false;
                return true; // swallow clicks on text so QListWidget doesn't toggle check state
            }
        } else if (event->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                const QPoint pos = me->position().toPoint();
                const Action hit = hitTest(index, option.rect, pos);
                const bool sameRow = (m_clickRow == index);
                const bool matchedAction = (sameRow && m_clickAction != Action::None && m_clickAction == hit);
                const bool matchedRadio = (sameRow && m_clickRadio
                                           && !index.data(IsCurrentUnsavedRole).toBool()
                                           && indicatorHitRect(option, index).contains(pos));
                m_clickRow = QPersistentModelIndex();
                m_clickAction = Action::None;
                m_clickRadio = false;
                if (matchedAction) {
                    const QString id = index.data(PresetIdRole).toString();
                    if (hit == Action::Save)
                        emit saveClicked();
                    else if (hit == Action::Update)
                        emit updateClicked();
                    else if (hit == Action::Rename)
                        emit renameClicked(id);
                    else if (hit == Action::Delete)
                        emit deleteClicked(id);
                } else if (matchedRadio) {
                    emit presetActivated(index.data(PresetIdRole).toString());
                }
                return true;
            }
        } else if (event->type() == QEvent::MouseButtonDblClick) {
            return true;
        } else if (event->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent *>(event)->key();
            if ((key == Qt::Key_Space || key == Qt::Key_Return || key == Qt::Key_Enter)
                && !index.data(IsCurrentUnsavedRole).toBool()) {
                emit presetActivated(index.data(PresetIdRole).toString());
                return true;
            }
        }
        return false;
    }

    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (object == m_view->viewport()) {
            const QEvent::Type type = event->type();
            if (type == QEvent::MouseMove || type == QEvent::MouseButtonPress
                || type == QEvent::MouseButtonRelease || type == QEvent::Leave) {
                QPersistentModelIndex overRow;
                Action overAction = Action::None;
                if (type != QEvent::Leave) {
                    const QPoint pos = static_cast<QMouseEvent *>(event)->position().toPoint();
                    const QModelIndex index = m_view->indexAt(pos);
                    if (index.isValid()) {
                        const Action hit = hitTest(index, m_view->visualRect(index), pos);
                        if (hit != Action::None) {
                            overRow = index;
                            overAction = hit;
                        }
                    }
                }
                QPersistentModelIndex nowPressedRow = m_pressedRow;
                Action nowPressedAction = m_pressedAction;
                if (type == QEvent::MouseButtonPress) {
                    nowPressedRow = overRow;
                    nowPressedAction = overAction;
                } else if (type == QEvent::MouseButtonRelease || type == QEvent::Leave) {
                    nowPressedRow = QPersistentModelIndex();
                    nowPressedAction = Action::None;
                }
                if (overRow != m_hoveredRow || overAction != m_hoveredAction
                    || nowPressedRow != m_pressedRow || nowPressedAction != m_pressedAction) {
                    m_hoveredRow = std::move(overRow);
                    m_hoveredAction = overAction;
                    m_pressedRow = std::move(nowPressedRow);
                    m_pressedAction = nowPressedAction;
                    m_view->viewport()->update();
                }
            }
        }
        return QStyledItemDelegate::eventFilter(object, event);
    }

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view,
                   const QStyleOptionViewItem &option, const QModelIndex &index) override
    {
        if (event->type() == QEvent::ToolTip) {
            const Action hit = hitTest(index, option.rect, event->pos());
            if (hit == Action::Save) {
                const QString text = index.data(CanUpdateRole).toBool()
                    ? tr("Save as new preset…")
                    : tr("Save current setup as a preset…");
                QToolTip::showText(event->globalPos(), text, view);
                return true;
            }
            if (hit == Action::Update) {
                const QString target = index.data(UpdateTargetNameRole).toString();
                QToolTip::showText(event->globalPos(), tr("Update \"%1\"").arg(target), view);
                return true;
            }
            if (hit == Action::Rename) {
                QToolTip::showText(event->globalPos(), tr("Rename preset"), view);
                return true;
            }
            if (hit == Action::Delete) {
                QToolTip::showText(event->globalPos(), tr("Delete preset"), view);
                return true;
            }
            const QString tip = index.data(TooltipRole).toString();
            if (!tip.isEmpty()) {
                QToolTip::showText(event->globalPos(), tip, view);
                return true;
            }
        }
        return QStyledItemDelegate::helpEvent(event, view, option, index);
    }

signals:
    void presetActivated(const QString &id);
    void saveClicked();
    void updateClicked();
    void renameClicked(const QString &id);
    void deleteClicked(const QString &id);

private:
    enum class Action { None, Save, Update, Rename, Delete };

    // Right to left.
    QList<Action> actions(const QModelIndex &index) const
    {
        QList<Action> list;
        if (index.data(CanSaveRole).toBool())
            list.append(Action::Save);
        if (index.data(CanUpdateRole).toBool())
            list.append(Action::Update);
        if (index.data(CanDeleteRole).toBool())
            list.append(Action::Delete);
        if (index.data(CanRenameRole).toBool())
            list.append(Action::Rename);
        return list;
    }

    const QIcon &actionIcon(Action action, const QModelIndex &index) const
    {
        if (action == Action::Save)
            return index.data(CanUpdateRole).toBool() ? m_saveAsIcon : m_saveIcon;
        if (action == Action::Update)
            return m_saveIcon;
        if (action == Action::Rename)
            return m_renameIcon;
        return m_deleteIcon;
    }

    QRect indicatorHitRect(const QStyleOptionViewItem &option, const QModelIndex &index) const
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
        const QRect ind = style->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &opt, opt.widget);
        const int pad = fstyleloader::scalePx(3);
        return ind.isValid() ? ind.adjusted(-pad, -pad, pad, pad) : QRect();
    }

    static QFont descriptionFont(const QFont &base)
    {
        QFont f = base;
        const qreal pt = f.pointSizeF() > 0 ? f.pointSizeF() * 0.85 : 8.0 * fstyleloader::textScale();
        f.setPointSizeF(std::max<qreal>(6.0, pt));
        return f;
    }

    QSize buttonSize() const
    {
        m_styleSource->ensurePolished();
        return m_styleSource->sizeHint();
    }

    QRect buttonRect(const QRect &row, int position) const
    {
        const QSize size = buttonSize();
        const int gap = fstyleloader::scalePx(kButtonGap);
        const int right = row.right() - fstyleloader::scalePx(2) - position * (size.width() + gap);
        return QRect(QPoint(right - size.width(), row.center().y() - size.height() / 2), size);
    }

    Action hitTest(const QModelIndex &index, const QRect &row, const QPoint &pos) const
    {
        const QList<Action> list = actions(index);
        for (int i = 0; i < list.size(); ++i) {
            if (buttonRect(row, i).contains(pos))
                return list.at(i);
        }
        return Action::None;
    }

    void drawButton(QPainter *painter, const QRect &rect, const QIcon &icon,
                    bool hovered, bool pressed) const
    {
        QStyleOptionToolButton opt;
        opt.initFrom(m_styleSource);
        opt.rect = rect;
        opt.state = QStyle::State_Enabled | QStyle::State_Raised;
        if (hovered)
            opt.state |= QStyle::State_MouseOver;
        if (pressed)
            opt.state |= QStyle::State_Sunken;
        opt.icon = icon;
        opt.iconSize = m_styleSource->iconSize();
        opt.toolButtonStyle = Qt::ToolButtonIconOnly;
        opt.features = QStyleOptionToolButton::None;
        m_styleSource->style()->drawComplexControl(QStyle::CC_ToolButton, &opt, painter, m_styleSource);
    }

    QAbstractItemView *m_view = nullptr;
    QToolButton *m_styleSource = nullptr;
    QIcon m_saveIcon;
    QIcon m_saveAsIcon;
    QIcon m_renameIcon;
    QIcon m_deleteIcon;
    QPersistentModelIndex m_hoveredRow;
    QPersistentModelIndex m_pressedRow;
    QPersistentModelIndex m_clickRow;
    Action m_hoveredAction = Action::None;
    Action m_pressedAction = Action::None;
    Action m_clickAction = Action::None;
    bool m_clickRadio = false;
};

DesktopProfilesSettings::DesktopProfilesSettings(QObject *parent,
                                                 std::optional<desktopprofiles::Paths> paths)
    : QObject(parent), custom_paths(std::move(paths))
{
    settings_item = new settings_page(QStringLiteral("appearance/presets"));
    connect(settings_item, &settings_category::opened, this, &DesktopProfilesSettings::reload_profiles);

    auto *list_group = new settings_widget_group(tr("Presets"));

    preset_list = new ListWidget;
    preset_list->setObjectName(QStringLiteral("presetList"));
    preset_list->setMinimumHeight(5);
    preset_list->setSelectionMode(QAbstractItemView::NoSelection);
    list_delegate = new PresetItemDelegate(preset_list);
    preset_list->setItemDelegate(list_delegate);
    list_group->add_child(new settings_widget(QString(), QString(), preset_list));
    settings_item->add_child(list_group);

    connect(list_delegate, &PresetItemDelegate::presetActivated, this, &DesktopProfilesSettings::activate_profile);
    connect(list_delegate, &PresetItemDelegate::saveClicked, this, &DesktopProfilesSettings::save_current_setup);
    connect(list_delegate, &PresetItemDelegate::updateClicked, this, &DesktopProfilesSettings::update_active_profile);
    connect(list_delegate, &PresetItemDelegate::renameClicked, this, &DesktopProfilesSettings::rename_profile);
    connect(list_delegate, &PresetItemDelegate::deleteClicked, this, &DesktopProfilesSettings::delete_profile);

    warning_label = new QLabel;
    warning_label->setObjectName(QStringLiteral("profileWarningLabel"));
    warning_label->setWordWrap(true);
    warning_label->hide();
    settings_item->add_child(new settings_widget(QString(), QString(), warning_label, true));

    undo_bar = new UndoBar;
    connect(undo_bar, &UndoBar::undoRequested, this, &DesktopProfilesSettings::undo_last_switch);
    settings_item->add_child(new settings_widget(QString(), QString(), undo_bar, true));

    auto *note = new QLabel(tr(
        "Switching presets leaves hotkeys, displays, mounts, autostart, taskbar pins, "
        "quicklaunch launchers, and desktop icon positions unchanged."));
    note->setObjectName(QStringLiteral("settingsNoteLabel"));
    note->setWordWrap(true);
    settings_item->add_child(new settings_widget(QString(), QString(), note, true));
}

void DesktopProfilesSettings::reload_profiles()
{
    warning_label->hide();
    undo_bar->dismiss();
    refresh_ui();
}

desktopprofiles::Paths DesktopProfilesSettings::effective_paths() const
{
    return custom_paths ? *custom_paths : desktopprofiles::Paths::standard();
}

const desktopprofiles::ProfileInfo *DesktopProfilesSettings::find_profile(const QString &id) const
{
    for (const desktopprofiles::ProfileInfo &p : profiles) {
        if (p.id == id)
            return &p;
    }
    return nullptr;
}

void DesktopProfilesSettings::refresh_ui()
{
    const desktopprofiles::Paths paths = effective_paths();
    profiles = desktopprofiles::list(paths);
    active_id = desktopprofiles::activeProfileId(paths);

    const desktopprofiles::ProfileInfo *activeInfo = find_profile(active_id);
    if (!activeInfo && !active_id.isEmpty()) {
        active_id.clear();
        desktopprofiles::setActiveProfileId(QString(), paths);
    }

    active_modified = activeInfo ? desktopprofiles::isModified(activeInfo->id, paths) : false;
    const bool showCurrentUnsaved = !activeInfo || active_modified;
    const bool canUpdate = activeInfo && active_modified && !activeInfo->builtin && !activeInfo->isPrevious;

    const QSignalBlocker blocker(preset_list);
    preset_list->clear();

    if (showCurrentUnsaved) {
        auto *currentItem = new QListWidgetItem(tr("Current (unsaved)"));
        currentItem->setFlags(currentItem->flags() | Qt::ItemIsUserCheckable);
        currentItem->setCheckState(Qt::Checked);
        currentItem->setData(IsCurrentUnsavedRole, true);
        const QString desc = (activeInfo && active_modified)
            ? tr("Modified from %1").arg(activeInfo->name)
            : tr("Your current desktop settings");
        currentItem->setData(DescriptionRole, desc);
        currentItem->setData(TooltipRole, desc);
        currentItem->setData(CanSaveRole, true);
        currentItem->setData(CanUpdateRole, canUpdate);
        if (canUpdate)
            currentItem->setData(UpdateTargetNameRole, activeInfo->name);
        preset_list->addItem(currentItem);
    }

    for (const desktopprofiles::ProfileInfo &p : std::as_const(profiles)) {
        auto *item = new QListWidgetItem(p.name);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        const bool isActiveClean = (!showCurrentUnsaved && p.id == active_id);
        item->setCheckState(isActiveClean ? Qt::Checked : Qt::Unchecked);
        item->setData(PresetIdRole, p.id);
        item->setData(DescriptionRole, presetSubtitle(p));
        item->setData(TooltipRole, presetTooltip(p));
        if (p.builtin)
            item->setData(TagTextRole, tr(" · Built-in"));
        item->setData(CanRenameRole, !p.builtin && !p.isPrevious);
        item->setData(CanDeleteRole, !p.builtin);
        preset_list->addItem(item);
    }
}

void DesktopProfilesSettings::save_current_setup()
{
    auto *dialog = new QDialog(preset_list->window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Save Preset"));
    dialog->setModal(true);
    dialog->setMinimumWidth(fstyleloader::scalePx(380));

    auto *layout = new QVBoxLayout(dialog);
    auto *form = new QFormLayout;

    auto *nameEdit = new QLineEdit(dialog);
    nameEdit->setPlaceholderText(tr("e.g. Work, Compact, Presentation"));
    auto *descEdit = new QLineEdit(dialog);
    descEdit->setPlaceholderText(tr("Optional description"));
    form->addRow(tr("Name:"), nameEdit);
    form->addRow(tr("Description:"), descEdit);
    layout->addLayout(form);

    auto *includeGroup = new QGroupBox(tr("Include in preset"), dialog);
    auto *includeLayout = new QVBoxLayout(includeGroup);
    auto *panelsCheck = new QCheckBox(tr("Panels and applet settings"), includeGroup);
    panelsCheck->setChecked(true);
    auto *themeCheck = new QCheckBox(tr("Theme"), includeGroup);
    themeCheck->setChecked(true);
    auto *accentCheck = new QCheckBox(tr("Accent color"), includeGroup);
    accentCheck->setChecked(true);
    auto *iconsCheck = new QCheckBox(tr("Icon theme"), includeGroup);
    iconsCheck->setChecked(true);
    auto *uiSizeCheck = new QCheckBox(tr("UI and text size"), includeGroup);
    uiSizeCheck->setChecked(true);
    auto *fontsCheck = new QCheckBox(tr("Fonts"), includeGroup);
    auto *wallpaperCheck = new QCheckBox(tr("Wallpaper"), includeGroup);

    const QList<QCheckBox *> checks = {
        panelsCheck, themeCheck, accentCheck, iconsCheck, uiSizeCheck, fontsCheck, wallpaperCheck,
    };
    for (QCheckBox *cb : checks)
        includeLayout->addWidget(cb);
    layout->addWidget(includeGroup);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, dialog);
    QPushButton *okBtn = buttons->button(QDialogButtonBox::Save);
    okBtn->setEnabled(false);
    layout->addWidget(buttons);

    auto updateSaveEnabled = [okBtn, nameEdit, checks] {
        const bool hasName = !nameEdit->text().trimmed().isEmpty();
        const bool hasAny = std::any_of(checks.cbegin(), checks.cend(),
                                        [](const QCheckBox *cb) { return cb->isChecked(); });
        okBtn->setEnabled(hasName && hasAny);
    };
    connect(nameEdit, &QLineEdit::textChanged, dialog, updateSaveEnabled);
    for (QCheckBox *cb : checks)
        connect(cb, &QCheckBox::toggled, dialog, updateSaveEnabled);

    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog,
            [this, dialog, nameEdit, descEdit, panelsCheck, themeCheck, accentCheck,
             iconsCheck, uiSizeCheck, fontsCheck, wallpaperCheck] {
        const QString name = nameEdit->text().trimmed();
        if (name.isEmpty())
            return;

        desktopprofiles::SaveOptions opts;
        opts.name = name;
        opts.description = descEdit->text().trimmed();
        opts.includePanels = panelsCheck->isChecked();
        opts.includeTheme = themeCheck->isChecked();
        opts.includeAccent = accentCheck->isChecked();
        opts.includeIconTheme = iconsCheck->isChecked();
        opts.includeUiSize = uiSizeCheck->isChecked();
        opts.includeFonts = fontsCheck->isChecked();
        opts.includeWallpaper = wallpaperCheck->isChecked();

        const desktopprofiles::Paths paths = effective_paths();
        const QString id = desktopprofiles::generateId(name, paths);
        QString err;
        if (!desktopprofiles::saveCurrent(id, opts, &err, paths)) {
            QMessageBox::warning(dialog, tr("Save Preset"),
                                 tr("Could not save preset: %1").arg(err));
            return;
        }
        desktopprofiles::setActiveProfileId(id, paths);
        dialog->accept();
        warning_label->hide();
        refresh_ui();
        settingsrow::flash(settingsrow::row_of(preset_list), "saved", "true", 1000);
    });

    nameEdit->setFocus();
    dialog->open();
}

void DesktopProfilesSettings::update_active_profile()
{
    if (active_id.isEmpty())
        return;

    QString err;
    if (!desktopprofiles::updateProfile(active_id, &err, effective_paths())) {
        QMessageBox::warning(preset_list->window(), tr("Update Preset"),
                             tr("Could not update preset: %1").arg(err));
        settingsrow::flash(settingsrow::row_of(preset_list), "saved", "error", 3000);
        return;
    }

    warning_label->hide();
    refresh_ui();
    settingsrow::flash(settingsrow::row_of(preset_list), "saved", "true", 1000);
}

void DesktopProfilesSettings::activate_profile(const QString &id)
{
    if (id.isEmpty())
        return;
    if (id == active_id && !active_modified)
        return;
    apply_profile(id, /*show_undo=*/true);
}

void DesktopProfilesSettings::apply_profile(const QString &id, bool show_undo)
{
    const desktopprofiles::ApplyResult result = desktopprofiles::applyFiles(id, /*savePrevious=*/true, effective_paths());
    if (!result.ok) {
        QMessageBox::warning(preset_list->window(), tr("Apply Preset"),
                             tr("Could not apply preset: %1").arg(result.error));
        return;
    }

    if (result.panelsChanged)
        emit settings_item->panels_changed();

    if (result.warnings.isEmpty()) {
        warning_label->hide();
    } else {
        warning_label->setText(result.warnings.join(QLatin1Char('\n')));
        warning_label->show();
    }

    if (show_undo)
        undo_bar->showMessage(tr("Switched to %1").arg(result.appliedName));
    else
        undo_bar->dismiss();

    refresh_ui();

    desktopprofiles::executeReload(result, this, [this] {
        refresh_ui();
    });
}

void DesktopProfilesSettings::undo_last_switch()
{
    if (!desktopprofiles::find(QLatin1String(desktopprofiles::kPreviousProfileId), effective_paths()))
        return;
    apply_profile(QLatin1String(desktopprofiles::kPreviousProfileId), /*show_undo=*/false);
}

void DesktopProfilesSettings::rename_profile(const QString &id)
{
    const desktopprofiles::ProfileInfo *info = find_profile(id);
    if (!info || info->builtin || info->isPrevious)
        return;

    const QString targetId = info->id;
    auto *dialog = new QDialog(preset_list->window());
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(tr("Rename Preset"));
    dialog->setModal(true);
    dialog->setMinimumWidth(fstyleloader::scalePx(340));

    auto *layout = new QVBoxLayout(dialog);
    auto *form = new QFormLayout;

    auto *nameEdit = new QLineEdit(info->name, dialog);
    auto *descEdit = new QLineEdit(info->description, dialog);
    descEdit->setPlaceholderText(tr("Optional description"));
    form->addRow(tr("Name:"), nameEdit);
    form->addRow(tr("Description:"), descEdit);
    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, dialog);
    QPushButton *okBtn = buttons->button(QDialogButtonBox::Save);
    layout->addWidget(buttons);

    connect(nameEdit, &QLineEdit::textChanged, okBtn, [okBtn](const QString &text) {
        okBtn->setEnabled(!text.trimmed().isEmpty());
    });
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, dialog, [this, dialog, targetId, nameEdit, descEdit] {
        QString err;
        if (!desktopprofiles::renameProfile(targetId, nameEdit->text(), descEdit->text(), &err, effective_paths())) {
            QMessageBox::warning(dialog, tr("Rename Preset"),
                                 tr("Could not rename preset: %1").arg(err));
            return;
        }
        dialog->accept();
        refresh_ui();
    });

    nameEdit->selectAll();
    nameEdit->setFocus();
    dialog->open();
}

void DesktopProfilesSettings::delete_profile(const QString &id)
{
    const desktopprofiles::ProfileInfo *info = find_profile(id);
    if (!info || info->builtin)
        return;

    const QString targetId = info->id;
    const QString targetName = info->name;
    auto *box = new QMessageBox(
        QMessageBox::Question,
        tr("Delete Preset"),
        tr("Delete the preset \"%1\"? This cannot be undone.").arg(targetName),
        QMessageBox::Cancel,
        preset_list->window());
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setDefaultButton(box->addButton(tr("Delete"), QMessageBox::AcceptRole));
    connect(box, &QDialog::accepted, this, [this, targetId] {
        QString err;
        if (!desktopprofiles::deleteProfile(targetId, &err, effective_paths())) {
            QMessageBox::warning(preset_list->window(), tr("Delete Preset"),
                                 tr("Could not delete preset: %1").arg(err));
            return;
        }
        refresh_ui();
    });
    box->open();
}

#include "desktopprofilessettings.moc"
