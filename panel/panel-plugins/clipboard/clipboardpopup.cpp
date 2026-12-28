// SPDX-License-Identifier: LGPL-3.0-or-later

#include "clipboardpopup.h"
#include "popupscale.h"

#include <QAbstractListModel>
#include <QCache>
#include <QDateTime>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QStyle>
#include <QStyleOption>
#include <QStyleOptionToolButton>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int kSearchDebounceMs = 100;
constexpr int kThumbMaxW = 160;
constexpr int kThumbMaxH = 88;
constexpr int kThumbCacheMaxBytes = 4 * 1024 * 1024;

constexpr int kRowGap = 2;
constexpr int kContentActionsGap = 8;
constexpr int kContentMetaGap = 3;
constexpr int kActionBtnGap = 2;
constexpr int kFileIconPx = 18;
constexpr int kFileIconGap = 6;
constexpr int kScrollbarGap = 4;

QIcon firstThemeIcon(const QStringList &names) {
    for (const QString &name : names) {
        if (!name.isEmpty() && QIcon::hasThemeIcon(name))
            return QIcon::fromTheme(name);
    }
    return QIcon();
}

QToolButton *makeToolButton(const QString &objectName, const QString &tip,
                            QWidget *parent, const QIcon &icon = QIcon()) {
    auto *btn = new QToolButton(parent);
    btn->setObjectName(objectName);
    btn->setAutoRaise(true);
    btn->setFocusPolicy(Qt::NoFocus);
    if (!icon.isNull())
        btn->setIcon(icon);
    if (!tip.isEmpty())
        btn->setToolTip(tip);
    return btn;
}

QString formatByteSize(qint64 bytes) {
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', bytes < 10240 ? 1 : 0));
    return QStringLiteral("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 1));
}

QString formatRelativeTime(qint64 timestampMs) {
    if (timestampMs <= 0)
        return {};
    const qint64 secs = qMax<qint64>(0, (QDateTime::currentMSecsSinceEpoch() - timestampMs) / 1000);
    if (secs < 60)
        return ClipboardPopup::tr("Just now");
    if (secs < 3600)
        return ClipboardPopup::tr("%1m ago").arg(secs / 60);
    if (secs < 86400)
        return ClipboardPopup::tr("%1h ago").arg(secs / 3600);
    return ClipboardPopup::tr("%1d ago").arg(secs / 86400);
}

QString buildMetaText(const clipboard::ClipboardItem &item) {
    QStringList parts;
    if (item.active)
        parts.append(ClipboardPopup::tr("Current"));
    if (item.isText()) {
        if (item.lineCount > 1)
            parts.append(ClipboardPopup::tr("%1 lines").arg(item.lineCount));
        parts.append(ClipboardPopup::tr("%1 chars").arg(item.charCount));
    } else if (item.isImage()) {
        parts.append(QStringLiteral("%1×%2").arg(item.imageWidth).arg(item.imageHeight));
        if (item.byteSize > 0)
            parts.append(formatByteSize(item.byteSize));
    } else if (item.isFiles()) {
        parts.append(item.fileCount == 1 ? ClipboardPopup::tr("1 file")
                                         : ClipboardPopup::tr("%1 files").arg(item.fileCount));
    }
    const QString rel = formatRelativeTime(item.timestamp);
    if (!rel.isEmpty())
        parts.append(rel);
    return parts.join(QStringLiteral(" · "));
}

int previewLineCount(const QString &rawText) {
    return rawText.contains(QLatin1Char('\n')) ? 2 : 1;
}

QStringList elidedPreviewLines(const QString &rawText, const QFontMetrics &fm, int maxWidth) {
    const int width = qMax(1, maxWidth);
    const qsizetype nl = rawText.indexOf(QLatin1Char('\n'));
    if (nl < 0)
        return {fm.elidedText(rawText, Qt::ElideRight, width)};
    const qsizetype nl2 = rawText.indexOf(QLatin1Char('\n'), nl + 1);
    const QString second = nl2 < 0 ? rawText.mid(nl + 1) : rawText.mid(nl + 1, nl2 - nl - 1);
    return {
        fm.elidedText(rawText.left(nl), Qt::ElideRight, width),
        fm.elidedText(second, Qt::ElideRight, width)
    };
}

} // namespace

class ClipboardListModel : public QAbstractListModel {
    Q_OBJECT

public:
    struct Entry {
        bool isHeader = false;
        QString headerTitle;
        clipboard::ClipboardItem item;
        QString metaText;
    };

    explicit ClipboardListModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = QModelIndex()) const override {
        return parent.isValid() ? 0 : m_entries.size();
    }

    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
            return {};
        const Entry &e = m_entries.at(index.row());
        if (role == Qt::DisplayRole)
            return e.isHeader ? e.headerTitle : e.item.preview;
        return {};
    }

    Qt::ItemFlags flags(const QModelIndex &index) const override {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_entries.size())
            return Qt::NoItemFlags;
        return m_entries.at(index.row()).isHeader ? Qt::ItemIsEnabled
                                                  : (Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    }

    void setEntries(QList<Entry> entries) {
        beginResetModel();
        m_entries = std::move(entries);
        endResetModel();
    }

    const Entry *entryAt(int row) const {
        if (row < 0 || row >= m_entries.size())
            return nullptr;
        return &m_entries.at(row);
    }

    int findRowById(const QString &id) const {
        if (id.isEmpty())
            return -1;
        for (int i = 0; i < m_entries.size(); ++i) {
            if (!m_entries.at(i).isHeader && m_entries.at(i).item.id == id)
                return i;
        }
        return -1;
    }

    int firstItemRow() const {
        for (int i = 0; i < m_entries.size(); ++i) {
            if (!m_entries.at(i).isHeader)
                return i;
        }
        return -1;
    }

    int nextItemRow(int fromRow, int delta) const {
        if (m_entries.isEmpty() || delta == 0)
            return -1;
        const int step = delta > 0 ? 1 : -1;
        int row = fromRow < 0 ? (delta > 0 ? 0 : m_entries.size() - 1) : fromRow + step;
        while (row >= 0 && row < m_entries.size()) {
            if (!m_entries.at(row).isHeader)
                return row;
            row += step;
        }
        return (fromRow >= 0 && fromRow < m_entries.size() && !m_entries.at(fromRow).isHeader)
            ? fromRow : firstItemRow();
    }

private:
    QList<Entry> m_entries;
};

class ClipboardDelegate : public QStyledItemDelegate {
    Q_OBJECT

public:
    ClipboardDelegate(QListView *view, ClipboardListModel *model)
        : QStyledItemDelegate(view), m_view(view), m_model(model), m_thumbCache(kThumbCacheMaxBytes) {
        QWidget *vp = view->viewport();
        m_rowNormal = makeRowProto(vp, false, false);
        m_rowSelected = makeRowProto(vp, true, false);
        m_rowActive = makeRowProto(vp, false, true);

        m_thumbProto = new QFrame(vp);
        m_thumbProto->setObjectName(QStringLiteral("clipboardThumb"));
        m_thumbProto->hide();

        m_headerProto = new QLabel(vp);
        m_headerProto->setObjectName(QStringLiteral("clipboardSectionHeader"));
        m_headerProto->hide();

        m_previewProto = new QLabel(vp);
        m_previewProto->setObjectName(QStringLiteral("clipboardPreview"));
        m_previewProto->hide();

        m_metaProto = new QLabel(vp);
        m_metaProto->setObjectName(QStringLiteral("clipboardMeta"));
        m_metaProto->hide();

        m_actionBtnProto = makeToolButton(QStringLiteral("clipboardActionButton"), {}, vp);
        m_actionBtnProto->hide();

        refreshIcons();
        vp->setMouseTracking(true);
        vp->installEventFilter(this);
    }

    void setSelectedRow(int row) {
        if (m_selectedRow == row)
            return;
        const int prev = m_selectedRow;
        m_selectedRow = row;
        if (prev >= 0 && prev < m_model->rowCount())
            m_view->update(m_model->index(prev));
        if (row >= 0 && row < m_model->rowCount())
            m_view->update(m_model->index(row));
    }

    void clearInteractionState() {
        m_hoveredRow = -1;
        m_hoveredButton = HitButton::None;
        m_pressedRow = -1;
        m_pressedButton = HitButton::None;
        m_view->viewport()->unsetCursor();
    }

    void clearThumbCache() {
        m_thumbCache.clear();
    }

    void refreshTheme() {
        refreshIcons();
        for (QWidget *w : std::initializer_list<QWidget *>{
                 m_rowNormal, m_rowSelected, m_rowActive, m_thumbProto,
                 m_headerProto, m_previewProto, m_metaProto, m_actionBtnProto}) {
            w->style()->unpolish(w);
            w->style()->polish(w);
        }
    }

    int rowHeight(int row) const {
        const auto *entry = m_model->entryAt(row);
        if (!entry)
            return 0;
        const int rowGap = popupscale::px(kRowGap);
        if (entry->isHeader) {
            m_headerProto->ensurePolished();
            const QMargins hm = m_headerProto->contentsMargins();
            const QFontMetrics fm(m_headerProto->font());
            return hm.top() + fm.height() + hm.bottom() + rowGap;
        }

        m_rowNormal->ensurePolished();
        m_thumbProto->ensurePolished();
        m_previewProto->ensurePolished();
        m_metaProto->ensurePolished();
        const QMargins rm = m_rowNormal->contentsMargins();
        const QMargins tm = m_thumbProto->contentsMargins();
        const QFontMetrics previewFm(m_previewProto->font());
        const QFontMetrics metaFm(m_metaProto->font());

        int contentTopHeight = 0;
        const auto &item = entry->item;
        if (item.isImage()) {
            const QSize thumbSize = expectedThumbSize(item);
            if (thumbSize.isValid()) {
                contentTopHeight = thumbSize.height() + tm.top() + tm.bottom();
            } else {
                const int lines = previewLineCount(item.preview);
                contentTopHeight = lines == 2 ? previewFm.lineSpacing() + previewFm.height()
                                              : previewFm.height();
            }
        } else if (item.isFiles()) {
            const int lines = previewLineCount(item.preview);
            const int textH = lines == 2 ? previewFm.lineSpacing() + previewFm.height()
                                         : previewFm.height();
            contentTopHeight = qMax(popupscale::px(kFileIconPx), textH);
        } else {
            const int lines = previewLineCount(item.preview);
            contentTopHeight = lines == 2 ? previewFm.lineSpacing() + previewFm.height()
                                          : previewFm.height();
        }

        const int contentColH = contentTopHeight + popupscale::px(kContentMetaGap) + metaFm.height();
        const int btnH = actionButtonSize().height();
        const int innerH = qMax(contentColH, btnH);
        return rm.top() + innerH + rm.bottom() + rowGap;
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const int w = option.rect.width() > 0 ? option.rect.width() : m_view->viewport()->width();
        return QSize(qMax(1, w), rowHeight(index.row()));
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        const auto *entry = m_model->entryAt(index.row());
        if (!entry)
            return;

        painter->save();
        if (entry->isHeader) {
            paintHeader(painter, option.rect, entry->headerTitle);
            painter->restore();
            return;
        }

        const auto &item = entry->item;
        const QRect frameRect = rowFrameRect(option.rect);
        const bool isHovered = (index.row() == m_hoveredRow);
        const bool isSelected = (index.row() == m_selectedRow);

        // Precedence matches QSS: active > selected/hover > normal.
        QFrame *rowProto = item.active ? m_rowActive : (isSelected ? m_rowSelected : m_rowNormal);
        rowProto->ensurePolished();
        QStyleOption rowOpt;
        rowOpt.initFrom(rowProto);
        rowOpt.rect = frameRect;
        rowOpt.state = QStyle::State_Enabled;
        if (isHovered)
            rowOpt.state |= QStyle::State_MouseOver;
        rowProto->style()->drawPrimitive(QStyle::PE_Widget, &rowOpt, painter, rowProto);

        const QRect delRect = deleteButtonRect(frameRect);
        const QRect pinRect = pinButtonRect(frameRect);
        paintActionButton(painter, pinRect, item.pinned ? m_unpinIcon : m_pinIcon,
                          isHovered && m_hoveredButton == HitButton::Pin,
                          m_pressedRow == index.row() && m_pressedButton == HitButton::Pin);
        paintActionButton(painter, delRect, m_deleteIcon,
                          isHovered && m_hoveredButton == HitButton::Delete,
                          m_pressedRow == index.row() && m_pressedButton == HitButton::Delete);

        const QMargins rm = rowProto->contentsMargins();
        const int contentLeft = frameRect.left() + rm.left();
        const int contentRight = pinRect.left() - popupscale::px(kContentActionsGap);
        const int contentWidth = qMax(1, contentRight - contentLeft);
        int y = frameRect.top() + rm.top();

        m_previewProto->ensurePolished();
        m_metaProto->ensurePolished();
        const QFont previewFont = m_previewProto->font();
        const QColor previewColor = m_previewProto->palette().color(QPalette::WindowText);
        const QFontMetrics previewFm(previewFont);

        if (item.isImage()) {
            const QPixmap *pix = loadThumbnail(item.thumbnailPath, index);
            if (pix && !pix->isNull()) {
                m_thumbProto->ensurePolished();
                const QMargins tm = m_thumbProto->contentsMargins();
                const QSize dispSize = scaledThumbSize(pix->size());
                const QRect thumbOuter(contentLeft, y, dispSize.width() + tm.left() + tm.right(),
                                       dispSize.height() + tm.top() + tm.bottom());
                QStyleOption thumbOpt;
                thumbOpt.initFrom(m_thumbProto);
                thumbOpt.rect = thumbOuter;
                thumbOpt.state = QStyle::State_Enabled;
                m_thumbProto->style()->drawPrimitive(QStyle::PE_Widget, &thumbOpt, painter, m_thumbProto);
                const QRect imgRect(thumbOuter.left() + tm.left(), thumbOuter.top() + tm.top(),
                                    dispSize.width(), dispSize.height());
                if (dispSize == pix->size()) {
                    painter->drawPixmap(imgRect.topLeft(), *pix);
                } else {
                    painter->save();
                    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
                    painter->drawPixmap(imgRect, *pix);
                    painter->restore();
                }
                y += thumbOuter.height();
            } else {
                y += paintPreviewLines(painter, QRect(contentLeft, y, contentWidth, 0),
                                       item.preview, previewFont, previewColor, previewFm);
            }
        } else if (item.isFiles()) {
            const QIcon &icon = item.fileCount > 1 ? m_multiFileIcon : m_singleFileIcon;
            const int fileIconPx = popupscale::px(kFileIconPx);
            const int textLeft = contentLeft + fileIconPx + popupscale::px(kFileIconGap);
            const int textW = qMax(1, contentRight - textLeft);
            const QStringList lines = elidedPreviewLines(item.preview, previewFm, textW);
            const int textH = lines.size() == 2 ? previewFm.lineSpacing() + previewFm.height()
                                                : previewFm.height();
            const int rowH = qMax(fileIconPx, textH);
            const QRect iconRect(contentLeft, y + (rowH - fileIconPx) / 2, fileIconPx, fileIconPx);
            icon.paint(painter, iconRect, Qt::AlignCenter);
            paintLinesAt(painter, textLeft, y + (rowH - textH) / 2, textW, lines,
                         previewFont, previewColor, previewFm);
            y += rowH;
        } else {
            y += paintPreviewLines(painter, QRect(contentLeft, y, contentWidth, 0),
                                   item.preview, previewFont, previewColor, previewFm);
        }

        y += popupscale::px(kContentMetaGap);
        const QFont metaFont = m_metaProto->font();
        const QFontMetrics metaFm(metaFont);
        painter->setFont(metaFont);
        painter->setPen(m_metaProto->palette().color(QPalette::WindowText));
        const QString elidedMeta = metaFm.elidedText(entry->metaText, Qt::ElideRight, contentWidth);
        painter->drawText(QRect(contentLeft, y, contentWidth, metaFm.height()),
                          Qt::AlignLeft | Qt::AlignVCenter, elidedMeta);

        painter->restore();
    }

    bool helpEvent(QHelpEvent *event, QAbstractItemView *view,
                   const QStyleOptionViewItem &option, const QModelIndex &index) override {
        if (event->type() != QEvent::ToolTip)
            return QStyledItemDelegate::helpEvent(event, view, option, index);
        const auto *entry = m_model->entryAt(index.row());
        if (!entry || entry->isHeader) {
            QToolTip::hideText();
            return true;
        }
        const QRect frameRect = rowFrameRect(option.rect);
        const QPoint pos = event->pos();
        QString tip;
        if (pinButtonRect(frameRect).contains(pos))
            tip = entry->item.pinned ? ClipboardPopup::tr("Unpin") : ClipboardPopup::tr("Pin");
        else if (deleteButtonRect(frameRect).contains(pos))
            tip = ClipboardPopup::tr("Remove");
        else
            tip = entry->item.tooltip;

        if (!tip.isEmpty())
            QToolTip::showText(event->globalPos(), tip, view);
        else
            QToolTip::hideText();
        return true;
    }

signals:
    void itemActivated(const QString &id);
    void pinClicked(const QString &id, bool pinned);
    void removeClicked(const QString &id);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (watched != m_view->viewport())
            return QStyledItemDelegate::eventFilter(watched, event);

        switch (event->type()) {
        case QEvent::MouseMove: {
            const QPoint pos = static_cast<QMouseEvent *>(event)->position().toPoint();
            updateHover(pos);
            break;
        }
        case QEvent::Leave:
            clearHover();
            break;
        case QEvent::MouseButtonPress: {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                const QPoint pos = me->position().toPoint();
                updateHover(pos);
                m_pressedRow = m_hoveredRow;
                m_pressedButton = m_hoveredButton;
                if (m_pressedRow >= 0)
                    m_view->update(m_model->index(m_pressedRow));
                return true;
            }
            break;
        }
        case QEvent::MouseButtonRelease: {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                const QPoint pos = me->position().toPoint();
                updateHover(pos);
                const int pressRow = m_pressedRow;
                const HitButton pressBtn = m_pressedButton;
                m_pressedRow = -1;
                m_pressedButton = HitButton::None;
                if (pressRow >= 0 && pressRow < m_model->rowCount())
                    m_view->update(m_model->index(pressRow));

                if (pressRow >= 0 && pressRow == m_hoveredRow && pressBtn == m_hoveredButton) {
                    if (const auto *entry = m_model->entryAt(pressRow); entry && !entry->isHeader) {
                        if (pressBtn == HitButton::Pin)
                            emit pinClicked(entry->item.id, !entry->item.pinned);
                        else if (pressBtn == HitButton::Delete)
                            emit removeClicked(entry->item.id);
                        else
                            emit itemActivated(entry->item.id);
                    }
                }
                return true;
            }
            break;
        }
        default:
            break;
        }
        return QStyledItemDelegate::eventFilter(watched, event);
    }

private:
    enum class HitButton { None, Pin, Delete };

    static QFrame *makeRowProto(QWidget *parent, bool selected, bool active) {
        auto *f = new QFrame(parent);
        f->setObjectName(QStringLiteral("clipboardRow"));
        f->setProperty("selected", selected);
        f->setProperty("active", active);
        f->hide();
        return f;
    }

    void refreshIcons() {
        m_pinIcon = firstThemeIcon({QStringLiteral("window-pin"), QStringLiteral("pin")});
        m_unpinIcon = firstThemeIcon({QStringLiteral("window-unpin"), QStringLiteral("pin")});
        m_deleteIcon = firstThemeIcon({QStringLiteral("edit-delete"), QStringLiteral("window-close")});
        m_singleFileIcon = firstThemeIcon({QStringLiteral("text-x-generic"), QStringLiteral("folder")});
        m_multiFileIcon = firstThemeIcon({QStringLiteral("document-multiple"), QStringLiteral("folder"),
                                          QStringLiteral("text-x-generic")});
    }

    QSize actionButtonSize() const {
        m_actionBtnProto->ensurePolished();
        return m_actionBtnProto->sizeHint();
    }

    QRect rowFrameRect(const QRect &itemRect) const {
        const int rowGap = popupscale::px(kRowGap);
        const int topMargin = rowGap / 2;
        const int bottomMargin = rowGap - topMargin;
        const int rightPad = m_view->verticalScrollBar()->isVisible() ? popupscale::px(kScrollbarGap) : 0;
        return itemRect.adjusted(0, topMargin, -rightPad, -bottomMargin);
    }

    QRect deleteButtonRect(const QRect &frameRect) const {
        m_rowNormal->ensurePolished();
        const QSize sz = actionButtonSize();
        const int x = frameRect.right() - m_rowNormal->contentsMargins().right() - sz.width() + 1;
        const int y = frameRect.center().y() - sz.height() / 2;
        return QRect(QPoint(x, y), sz);
    }

    QRect pinButtonRect(const QRect &frameRect) const {
        const QRect del = deleteButtonRect(frameRect);
        return QRect(QPoint(del.left() - popupscale::px(kActionBtnGap) - del.width(), del.top()), del.size());
    }

    static QSize scaledThumbSize(const QSize &rawSize) {
        if (!rawSize.isValid())
            return {};
        const QSize bounds(popupscale::px(kThumbMaxW), popupscale::px(kThumbMaxH));
        return QSize(popupscale::px(rawSize.width()), popupscale::px(rawSize.height())).boundedTo(bounds);
    }

    QSize expectedThumbSize(const clipboard::ClipboardItem &item) const {
        if (item.thumbnailPath.isEmpty())
            return {};
        if (const QPixmap *cached = m_thumbCache.object(item.thumbnailPath))
            return cached->isNull() ? QSize() : scaledThumbSize(cached->size());
        if (item.imageWidth > 0 && item.imageHeight > 0)
            return QSize(item.imageWidth, item.imageHeight)
                .scaled(popupscale::px(kThumbMaxW), popupscale::px(kThumbMaxH), Qt::KeepAspectRatio);
        return {};
    }

    const QPixmap *loadThumbnail(const QString &path, const QModelIndex &index) const {
        if (path.isEmpty())
            return nullptr;
        if (const QPixmap *cached = m_thumbCache.object(path))
            return cached->isNull() ? nullptr : cached;

        QPixmap pix(path);
        if (pix.isNull()) {
            // Cache a sentinel so corrupt/missing files aren't retried every paint.
            m_thumbCache.insert(path, new QPixmap(), 1);
            QMetaObject::invokeMethod(const_cast<ClipboardDelegate *>(this),
                                      [this, idx = QPersistentModelIndex(index)] {
                if (idx.isValid())
                    emit const_cast<ClipboardDelegate *>(this)->sizeHintChanged(idx);
            }, Qt::QueuedConnection);
            return nullptr;
        }
        const int cost = qMax(1, pix.width() * pix.height() * 4);
        m_thumbCache.insert(path, new QPixmap(pix), cost);
        return m_thumbCache.object(path);
    }

    void paintHeader(QPainter *painter, const QRect &rect, const QString &title) const {
        m_headerProto->ensurePolished();
        const QMargins hm = m_headerProto->contentsMargins();
        const int rowGap = popupscale::px(kRowGap);
        const int topMargin = rowGap / 2;
        const int bottomMargin = rowGap - topMargin;
        painter->setFont(m_headerProto->font());
        painter->setPen(m_headerProto->palette().color(QPalette::WindowText));
        const QRect textRect = rect.adjusted(hm.left(), topMargin + hm.top(),
                                             -hm.right(), -(bottomMargin + hm.bottom()));
        painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, title);
    }

    void paintActionButton(QPainter *painter, const QRect &rect, const QIcon &icon,
                           bool hovered, bool pressed) const {
        m_actionBtnProto->ensurePolished();
        QStyleOptionToolButton opt;
        opt.initFrom(m_actionBtnProto);
        opt.rect = rect;
        opt.state = QStyle::State_Enabled | QStyle::State_Raised | QStyle::State_AutoRaise;
        if (hovered)
            opt.state |= QStyle::State_MouseOver;
        if (pressed)
            opt.state |= QStyle::State_Sunken;
        opt.icon = icon;
        opt.iconSize = m_actionBtnProto->iconSize();
        opt.toolButtonStyle = Qt::ToolButtonIconOnly;
        opt.features = QStyleOptionToolButton::None;
        m_actionBtnProto->style()->drawComplexControl(QStyle::CC_ToolButton, &opt, painter, m_actionBtnProto);
    }

    static int paintPreviewLines(QPainter *painter, const QRect &rect, const QString &rawText,
                                 const QFont &font, const QColor &color, const QFontMetrics &fm) {
        const QStringList lines = elidedPreviewLines(rawText, fm, rect.width());
        paintLinesAt(painter, rect.left(), rect.top(), rect.width(), lines, font, color, fm);
        return lines.size() == 2 ? fm.lineSpacing() + fm.height() : fm.height();
    }

    static void paintLinesAt(QPainter *painter, int x, int y, int width, const QStringList &lines,
                             const QFont &font, const QColor &color, const QFontMetrics &fm) {
        painter->setFont(font);
        painter->setPen(color);
        for (int i = 0; i < lines.size(); ++i) {
            painter->drawText(QRect(x, y + i * fm.lineSpacing(), width, fm.height()),
                              Qt::AlignLeft | Qt::AlignVCenter, lines.at(i));
        }
    }

    void updateHover(const QPoint &pos) {
        const QModelIndex idx = m_view->indexAt(pos);
        int newRow = -1;
        HitButton newBtn = HitButton::None;
        if (idx.isValid()) {
            const auto *entry = m_model->entryAt(idx.row());
            if (entry && !entry->isHeader) {
                const QRect frameRect = rowFrameRect(m_view->visualRect(idx));
                if (frameRect.contains(pos)) {
                    newRow = idx.row();
                    if (pinButtonRect(frameRect).contains(pos))
                        newBtn = HitButton::Pin;
                    else if (deleteButtonRect(frameRect).contains(pos))
                        newBtn = HitButton::Delete;
                }
            }
        }

        if (newRow != m_hoveredRow || newBtn != m_hoveredButton) {
            const int prevRow = m_hoveredRow;
            m_hoveredRow = newRow;
            m_hoveredButton = newBtn;
            if (prevRow >= 0 && prevRow < m_model->rowCount())
                m_view->update(m_model->index(prevRow));
            if (newRow >= 0 && newRow < m_model->rowCount())
                m_view->update(m_model->index(newRow));

            if (newRow >= 0 && newBtn == HitButton::None)
                m_view->viewport()->setCursor(Qt::PointingHandCursor);
            else
                m_view->viewport()->unsetCursor();
        }
    }

    void clearHover() {
        const int prevRow = m_hoveredRow;
        const int prevPress = m_pressedRow;
        m_hoveredRow = -1;
        m_hoveredButton = HitButton::None;
        m_pressedRow = -1;
        m_pressedButton = HitButton::None;
        m_view->viewport()->unsetCursor();
        if (prevRow >= 0 && prevRow < m_model->rowCount())
            m_view->update(m_model->index(prevRow));
        if (prevPress >= 0 && prevPress != prevRow && prevPress < m_model->rowCount())
            m_view->update(m_model->index(prevPress));
    }

    QListView *m_view = nullptr;
    ClipboardListModel *m_model = nullptr;
    mutable QCache<QString, QPixmap> m_thumbCache;

    QFrame *m_rowNormal = nullptr;
    QFrame *m_rowSelected = nullptr;
    QFrame *m_rowActive = nullptr;
    QFrame *m_thumbProto = nullptr;
    QLabel *m_headerProto = nullptr;
    QLabel *m_previewProto = nullptr;
    QLabel *m_metaProto = nullptr;
    QToolButton *m_actionBtnProto = nullptr;

    QIcon m_pinIcon;
    QIcon m_unpinIcon;
    QIcon m_deleteIcon;
    QIcon m_singleFileIcon;
    QIcon m_multiFileIcon;

    int m_selectedRow = -1;
    int m_hoveredRow = -1;
    HitButton m_hoveredButton = HitButton::None;
    int m_pressedRow = -1;
    HitButton m_pressedButton = HitButton::None;
};

namespace {

class ClipboardListView : public QListView {
public:
    ClipboardListView(ClipboardListModel *model, QWidget *parent = nullptr)
        : QListView(parent), m_model(model) {
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }

    void setClipboardDelegate(ClipboardDelegate *delegate) { m_delegate = delegate; }

    QSize sizeHint() const override {
        ensurePolished();
        if (!m_delegate || !m_model)
            return QListView::sizeHint();
        const int maxH = maximumHeight();
        int totalHeight = 0;
        const int count = m_model->rowCount();
        for (int i = 0; i < count && (maxH >= QWIDGETSIZE_MAX || totalHeight < maxH); ++i)
            totalHeight += m_delegate->rowHeight(i);
        const QMargins m = contentsMargins();
        const int h = qMax(1, totalHeight + 2 * frameWidth() + m.top() + m.bottom() + 2);
        return QSize(QListView::sizeHint().width(), h);
    }

    QSize minimumSizeHint() const override {
        return QSize(0, sizeHint().height());
    }

private:
    ClipboardListModel *m_model = nullptr;
    ClipboardDelegate *m_delegate = nullptr;
};

} // namespace

ClipboardPopup::ClipboardPopup(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("clipboardPopup"));
    popupscale::watch(this);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    popupscale::setSpacing(root, 6);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    popupscale::setSpacing(header, 4);

    m_searchTimer.setSingleShot(true);
    m_searchTimer.setInterval(kSearchDebounceMs);
    connect(&m_searchTimer, &QTimer::timeout, this, [this] {
        emit searchChanged(m_searchEdit->text());
    });

    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setObjectName(QStringLiteral("clipboardSearch"));
    m_searchEdit->setPlaceholderText(tr("Search clipboard…"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->installEventFilter(this);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (text.isEmpty()) {
            m_searchTimer.stop();
            emit searchChanged(text);
        } else {
            m_searchTimer.start();
        }
    });
    header->addWidget(m_searchEdit, 1);

    m_pauseBtn = makeToolButton(QStringLiteral("clipboardHeaderButton"), QString(), this);
    m_pauseBtn->setCheckable(true);
    connect(m_pauseBtn, &QToolButton::toggled, this, &ClipboardPopup::pauseToggled);
    header->addWidget(m_pauseBtn);

    m_clearBtn = makeToolButton(QStringLiteral("clipboardHeaderButton"),
                                tr("Clear unpinned history"), this,
                                firstThemeIcon({QStringLiteral("edit-clear-history"),
                                                QStringLiteral("edit-clear-all"),
                                                QStringLiteral("edit-clear")}));
    connect(m_clearBtn, &QToolButton::clicked, this, &ClipboardPopup::clearRequested);
    header->addWidget(m_clearBtn);

    root->addLayout(header);

    m_pausedBanner = new QLabel(tr("Recording paused"), this);
    m_pausedBanner->setObjectName(QStringLiteral("clipboardPausedBanner"));
    m_pausedBanner->setAlignment(Qt::AlignCenter);
    m_pausedBanner->hide();
    root->addWidget(m_pausedBanner);

    m_emptyLabel = new QLabel(tr("Clipboard is empty"), this);
    m_emptyLabel->setObjectName(QStringLiteral("clipboardEmptyLabel"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(m_emptyLabel);

    m_model = new ClipboardListModel(this);

    auto *listView = new ClipboardListView(m_model, this);
    m_listView = listView;
    m_listView->setObjectName(QStringLiteral("clipboardList"));
    m_listView->setFrameShape(QFrame::NoFrame);
    m_listView->viewport()->setAutoFillBackground(false);
    m_listView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_listView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_listView->setSelectionMode(QAbstractItemView::NoSelection);
    m_listView->setFocusPolicy(Qt::NoFocus);
    m_listView->setModel(m_model);

    m_delegate = new ClipboardDelegate(m_listView, m_model);
    listView->setClipboardDelegate(m_delegate);
    m_listView->setItemDelegate(m_delegate);
    connect(m_delegate, &ClipboardDelegate::itemActivated, this, &ClipboardPopup::selectRequested);
    connect(m_delegate, &ClipboardDelegate::pinClicked, this, &ClipboardPopup::pinRequested);
    connect(m_delegate, &ClipboardDelegate::removeClicked, this, &ClipboardPopup::removeRequested);
    connect(m_delegate, &QAbstractItemDelegate::sizeHintChanged, this, &ClipboardPopup::updateListHeight);

    root->addWidget(m_listView);
    m_listView->hide();

    setPaused(false);
}

void ClipboardPopup::setPaused(bool paused) {
    const QSignalBlocker blocker(m_pauseBtn);
    m_pauseBtn->setChecked(paused);
    m_pauseBtn->setIcon(firstThemeIcon(paused
        ? QStringList{QStringLiteral("media-playback-start"), QStringLiteral("media-playback-pause")}
        : QStringList{QStringLiteral("media-playback-pause")}));
    m_pauseBtn->setToolTip(paused ? tr("Resume recording") : tr("Pause recording"));
    m_pausedBanner->setVisible(paused);
    adjustSize();
}

void ClipboardPopup::resetForShow() {
    m_searchTimer.stop();
    if (!m_searchEdit->text().isEmpty()) {
        const QSignalBlocker blocker(m_searchEdit);
        m_searchEdit->clear();
    }
    m_delegate->clearInteractionState();
    m_listView->scrollToTop();
    setSelectedRow(m_model->firstItemRow());
}

void ClipboardPopup::focusSearch() {
    m_searchEdit->setFocus();
    m_searchEdit->selectAll();
}

QString ClipboardPopup::searchQuery() const {
    return m_searchEdit->text();
}

void ClipboardPopup::setItems(const QList<clipboard::ClipboardItem> &items, bool serviceAvailable) {
    QString prevSelectedId;
    if (const auto *cur = m_model->entryAt(m_selectedRow); cur && !cur->isHeader)
        prevSelectedId = cur->item.id;

    m_delegate->clearInteractionState();
    if (items.isEmpty() && searchQuery().trimmed().isEmpty())
        m_delegate->clearThumbCache();

    const bool hasUnpinned = std::any_of(items.cbegin(), items.cend(),
                                         [](const clipboard::ClipboardItem &it) { return !it.pinned; });
    m_clearBtn->setEnabled(serviceAvailable && hasUnpinned);

    if (!serviceAvailable || items.isEmpty()) {
        m_model->setEntries({});
        m_selectedRow = -1;
        m_delegate->setSelectedRow(-1);
        m_listView->hide();
        if (!serviceAvailable)
            m_emptyLabel->setText(tr("Clipboard service unavailable"));
        else if (!searchQuery().trimmed().isEmpty())
            m_emptyLabel->setText(tr("No matching items"));
        else
            m_emptyLabel->setText(tr("Clipboard is empty"));
        m_emptyLabel->show();
        updateGeometry();
        adjustSize();
        return;
    }

    QList<clipboard::ClipboardItem> pinnedItems;
    QList<clipboard::ClipboardItem> historyItems;
    for (const clipboard::ClipboardItem &it : items)
        (it.pinned ? pinnedItems : historyItems).append(it);

    const bool showHeaders = !pinnedItems.isEmpty() && !historyItems.isEmpty();
    QList<ClipboardListModel::Entry> entries;
    entries.reserve(items.size() + (showHeaders ? 2 : 0));
    auto appendSection = [&](const QString &title, const QList<clipboard::ClipboardItem> &section) {
        if (section.isEmpty())
            return;
        if (showHeaders) {
            ClipboardListModel::Entry hdr;
            hdr.isHeader = true;
            hdr.headerTitle = title;
            entries.append(std::move(hdr));
        }
        for (const clipboard::ClipboardItem &it : section) {
            ClipboardListModel::Entry e;
            e.item = it;
            e.metaText = buildMetaText(it);
            entries.append(std::move(e));
        }
    };
    appendSection(tr("Pinned"), pinnedItems);
    appendSection(tr("History"), historyItems);

    m_model->setEntries(std::move(entries));
    m_emptyLabel->hide();
    m_listView->show();
    updateListHeight();

    const int restored = m_model->findRowById(prevSelectedId);
    m_selectedRow = -1;
    setSelectedRow(restored >= 0 ? restored : m_model->firstItemRow());
}

void ClipboardPopup::updateListHeight() {
    if (m_listView->isHidden())
        return;
    m_listView->updateGeometry();
    updateGeometry();
    adjustSize();
}

void ClipboardPopup::setSelectedRow(int row) {
    if (row < 0 || row >= m_model->rowCount()) {
        m_selectedRow = -1;
        m_delegate->setSelectedRow(-1);
        return;
    }
    m_selectedRow = row;
    m_delegate->setSelectedRow(row);
    m_listView->scrollTo(m_model->index(row), QAbstractItemView::EnsureVisible);
}

bool ClipboardPopup::handleNavigationKey(QKeyEvent *event) {
    switch (event->key()) {
    case Qt::Key_Down: {
        const int next = m_model->nextItemRow(m_selectedRow, 1);
        if (next >= 0)
            setSelectedRow(next);
        return true;
    }
    case Qt::Key_Up: {
        const int prev = m_model->nextItemRow(m_selectedRow, -1);
        if (prev >= 0)
            setSelectedRow(prev);
        return true;
    }
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (const auto *cur = m_model->entryAt(m_selectedRow); cur && !cur->isHeader)
            emit selectRequested(cur->item.id);
        return true;
    case Qt::Key_Delete:
        if (event->modifiers() & Qt::ShiftModifier) {
            if (const auto *cur = m_model->entryAt(m_selectedRow); cur && !cur->isHeader) {
                emit removeRequested(cur->item.id);
                return true;
            }
        }
        return false;
    case Qt::Key_Escape:
        if (!m_searchEdit->text().isEmpty())
            m_searchEdit->clear();
        else
            emit closeRequested();
        return true;
    default:
        return false;
    }
}

void ClipboardPopup::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::ThemeChange || event->type() == QEvent::StyleChange
        || event->type() == QEvent::FontChange) {
        if (m_clearBtn) {
            m_clearBtn->setIcon(firstThemeIcon({QStringLiteral("edit-clear-history"),
                                                QStringLiteral("edit-clear-all"),
                                                QStringLiteral("edit-clear")}));
        }
        if (m_pauseBtn)
            setPaused(m_pauseBtn->isChecked());
        if (m_delegate) {
            m_delegate->refreshTheme();
            m_listView->doItemsLayout();
            updateListHeight();
        }
    }
}

bool ClipboardPopup::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_searchEdit && event->type() == QEvent::KeyPress) {
        if (handleNavigationKey(static_cast<QKeyEvent *>(event)))
            return true;
    }
    return QWidget::eventFilter(watched, event);
}

void ClipboardPopup::keyPressEvent(QKeyEvent *event) {
    if (handleNavigationKey(event)) {
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

#include "clipboardpopup.moc"
