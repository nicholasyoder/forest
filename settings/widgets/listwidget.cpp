// SPDX-License-Identifier: LGPL-3.0-or-later

#include "listwidget.h"

#include <QApplication>
#include <QEvent>
#include <QPainter>
#include <QStyle>
#include <forest-theme/foresttheme.h>

void CheckListDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option,
                              const QModelIndex &index) const
{
    QStyledItemDelegate::paint(painter, option, index);
    if (!(index.flags() & Qt::ItemIsUserCheckable)
        || index.data(Qt::CheckStateRole).toInt() != Qt::Checked) {
        return;
    }

    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    const QStyle *style = opt.widget ? opt.widget->style() : QApplication::style();
    const QRect ind = style->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &opt, opt.widget);
    if (ind.isValid())
        ListWidget::paintCheckmark(painter, ind, opt.palette, opt.state & QStyle::State_Enabled);
}

ListWidget::ListWidget(QWidget *parent)
    : QListWidget(parent)
{
    setItemDelegate(new CheckListDelegate(this));
    connect(this, &QListWidget::itemChanged, this, &ListWidget::onItemChanged);
    auto scheduleResize = [this] { QTimer::singleShot(0, this, &ListWidget::resize_widget); };
    connect(model(), &QAbstractItemModel::rowsInserted, this, scheduleResize);
    connect(model(), &QAbstractItemModel::rowsRemoved, this, scheduleResize);
    connect(model(), &QAbstractItemModel::modelReset, this, scheduleResize);
}

void ListWidget::changeEvent(QEvent *event)
{
    QListWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::FontChange)
        QTimer::singleShot(0, this, &ListWidget::resize_widget);
}

void ListWidget::paintCheckmark(QPainter *painter, const QRectF &indicatorRect,
                                const QPalette &palette, bool enabled)
{
    const QPalette::ColorGroup group = enabled ? QPalette::Normal : QPalette::Disabled;
    const QColor check = foresttheme::highlightedTextFor(palette.color(group, QPalette::Highlight));

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(QPen(check, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const QPointF c = indicatorRect.center();
    const qreal r = qMin(indicatorRect.width(), indicatorRect.height()) * 0.21;
    painter->drawLine(QPointF(c.x() - r, c.y() + r * 0.05),
                      QPointF(c.x() - r * 0.2, c.y() + r * 0.8));
    painter->drawLine(QPointF(c.x() - r * 0.2, c.y() + r * 0.8),
                      QPointF(c.x() + r * 1.05, c.y() - r * 0.65));
    painter->restore();
}
