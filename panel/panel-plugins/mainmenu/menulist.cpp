// SPDX-License-Identifier: LGPL-3.0-or-later

#include "menulist.h"
#include "menumodel.h"
#include "popupscale.h"

#include <QApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QStyledItemDelegate>

namespace {

constexpr int kDetailGap = 12;

class MenuDelegate : public QStyledItemDelegate
{
public:
    explicit MenuDelegate(MenuList *list) : QStyledItemDelegate(list), m_list(list), m_detailStyle(new QLabel(list))
    {
        m_detailStyle->setObjectName(QStringLiteral("mainMenuDetail")); // carries the QSS font and colour
        m_detailStyle->hide();
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        QStyleOptionViewItem opt = option;
        initStyleOption(&opt, index);
        const int row = index.row();
        opt.state &= ~(QStyle::State_MouseOver | QStyle::State_Selected | QStyle::State_HasFocus | QStyle::State_Sunken);
        opt.state.setFlag(QStyle::State_MouseOver, row == m_list->highlightedRow());
        opt.state.setFlag(QStyle::State_Sunken, row == m_list->checkedRow() || row == m_list->pressedRow());
        opt.showDecorationSelected = true; // makes the text rect span the row

        const QStyle *style = m_list->style();
        const QString detail = index.data(MenuModel::DetailRole).toString();
        if (detail.isEmpty()) {
            style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, m_list);
            return;
        }

        m_detailStyle->ensurePolished();
        const QFontMetrics detailMetrics(m_detailStyle->font());
        const QRect textRect = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, m_list);
        const int detailWidth = qMin(detailMetrics.horizontalAdvance(detail) + 1, textRect.width() / 2);
        opt.text = opt.fontMetrics.elidedText(opt.text, Qt::ElideRight,
                                              textRect.width() - detailWidth - popupscale::px(kDetailGap));
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, m_list);

        painter->save();
        painter->setFont(m_detailStyle->font());
        painter->setPen(m_detailStyle->palette().color(m_detailStyle->foregroundRole()));
        painter->drawText(textRect, Qt::AlignRight | Qt::AlignVCenter | Qt::TextSingleLine,
                          detailMetrics.elidedText(detail, Qt::ElideRight, detailWidth));
        painter->restore();
    }

private:
    MenuList *m_list;
    QLabel *m_detailStyle;
};

} // namespace

MenuList::MenuList(const QString &objectName, bool fitContents, QWidget *parent)
    : QListView(parent), m_model(new MenuModel(this)), m_fitContents(fitContents)
{
    setObjectName(objectName);
    setModel(m_model);
    setItemDelegate(new MenuDelegate(this));
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::NoFocus);
    setSelectionMode(QAbstractItemView::NoSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setUniformItemSizes(true);
    viewport()->setMouseTracking(true);
    if (fitContents) {
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        connect(m_model, &QAbstractItemModel::modelReset, this, &MenuList::updateGeometry);
        connect(m_model, &QAbstractItemModel::rowsInserted, this, &MenuList::updateGeometry);
        connect(m_model, &QAbstractItemModel::rowsRemoved, this, &MenuList::updateGeometry);
    }
}

void MenuList::updateRow(int row)
{
    if (row >= 0)
        update(m_model->index(row));
}

void MenuList::setHighlightedRow(int row)
{
    if (row == m_highlighted)
        return;
    updateRow(m_highlighted);
    m_highlighted = row;
    updateRow(row);
}

void MenuList::setCheckedRow(int row)
{
    updateRow(m_checked);
    m_checked = row;
    updateRow(row);
}

int MenuList::rowsPerPage() const
{
    const int height = sizeHintForRow(0);
    return height > 0 ? qMax(1, viewport()->height() / height) : 1;
}

void MenuList::resetMouse()
{
    updateRow(m_pressed);
    m_pressed = -1;
    m_mousePos.reset();
}

QSize MenuList::sizeHint() const
{
    if (!m_fitContents)
        return QSize(0, 0); // the theme's min-width/min-height decide
    ensurePolished();
    const QMargins margins = viewportMargins() + contentsMargins();
    return QSize(sizeHintForColumn(0) + margins.left() + margins.right(),
                 sizeHintForRow(0) * m_model->rowCount() + margins.top() + margins.bottom());
}

QSize MenuList::minimumSizeHint() const
{
    return sizeHint();
}

bool MenuList::viewportEvent(QEvent *event)
{
    if (event->type() == QEvent::Enter)
        m_mousePos = static_cast<QEnterEvent *>(event)->position().toPoint();
    return QListView::viewportEvent(event);
}

void MenuList::mousePressEvent(QMouseEvent *event)
{
    m_pressPos = event->position().toPoint();
    m_pressed = rowAt(m_pressPos);
    updateRow(m_pressed);
}

void MenuList::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint pos = event->position().toPoint();
    const bool moved = m_mousePos && *m_mousePos != pos;
    m_mousePos = pos;

    if (event->buttons() & Qt::LeftButton) {
        if (m_pressed >= 0 && (pos - m_pressPos).manhattanLength() > QApplication::startDragDistance()) {
            const int row = m_pressed;
            resetMouse(); // a drag swallows the release
            emit dragStarted(row);
        }
        return;
    }
    const int row = rowAt(pos);
    if (moved && row >= 0)
        emit hovered(row);
}

void MenuList::mouseReleaseEvent(QMouseEvent *event)
{
    const QPoint pos = event->position().toPoint();
    const int row = m_pressed;
    updateRow(row);
    m_pressed = -1;
    if (row < 0 || rowAt(pos) != row)
        return;
    if (event->button() == Qt::LeftButton)
        emit rowClicked(row);
    else if (event->button() == Qt::RightButton)
        emit contextMenuRequested(row, pos);
}
