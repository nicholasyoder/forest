// SPDX-License-Identifier: LGPL-3.0-or-later

#include "popupwidgets.h"

#include "panelbutton.h"

#include <QEvent>
#include <QLayout>
#include <QPainter>
#include <QScrollBar>
#include <QStyle>

ElidedLabel::ElidedLabel(const QString &fullText, Qt::TextElideMode mode, QWidget *parent)
    : QLabel(parent), m_fullText(fullText), m_mode(mode)
{
    setTextFormat(Qt::PlainText);
    setIndent(0);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    updateToolTip();
}

void ElidedLabel::setFullText(const QString &fullText, const QString &customToolTip)
{
    if (m_fullText == fullText && m_customToolTip == customToolTip)
        return;
    m_fullText = fullText;
    m_customToolTip = customToolTip;
    updateToolTip();
    update();
}

void ElidedLabel::setAutoToolTip(bool enable)
{
    m_autoToolTip = enable;
    updateToolTip();
}

QString ElidedLabel::elidedText() const
{
    const int w = contentsRect().width();
    if (w <= 0)
        return m_fullText;
    return fontMetrics().elidedText(m_fullText, m_mode, w);
}

QSize ElidedLabel::sizeHint() const
{
    ensurePolished();
    const QMargins m = contentsMargins();
    return QSize(m.left() + m.right(), fontMetrics().height() + m.top() + m.bottom());
}

QSize ElidedLabel::minimumSizeHint() const
{
    return sizeHint();
}

void ElidedLabel::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    drawFrame(&painter);
    const QRect cr = contentsRect();
    if (cr.width() <= 0 || m_fullText.isEmpty())
        return;
    const QString text = fontMetrics().elidedText(m_fullText, m_mode, cr.width());
    style()->drawItemText(&painter, cr, alignment() | Qt::TextSingleLine,
                          palette(), isEnabled(), text, foregroundRole());
}

void ElidedLabel::resizeEvent(QResizeEvent *event)
{
    QLabel::resizeEvent(event);
    updateToolTip();
}

void ElidedLabel::changeEvent(QEvent *event)
{
    QLabel::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
        updateGeometry();
        updateToolTip();
        update();
    }
}

void ElidedLabel::updateToolTip()
{
    if (!m_customToolTip.isEmpty()) {
        setToolTip(m_customToolTip);
    } else if (m_autoToolTip) {
        const bool clipped = contentsRect().width() > 0 && elidedText() != m_fullText;
        setToolTip(clipped ? m_fullText : QString());
    }
}

PopupIcon::PopupIcon(QWidget *parent) : QFrame(parent)
{
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void PopupIcon::setIcon(const QIcon &icon)
{
    m_icon = icon;
    update();
}

void PopupIcon::setIconSize(const QSize &size)
{
    if (size == m_iconSize)
        return;
    m_iconSize = size;
    updateGeometry();
    update();
}

QSize PopupIcon::sizeHint() const
{
    ensurePolished();
    return m_iconSize.grownBy(contentsMargins());
}

void PopupIcon::paintEvent(QPaintEvent *event)
{
    QFrame::paintEvent(event);
    QPainter painter(this);
    paintPanelIcon(&painter, m_icon, m_iconSize, contentsRect());
}

PopupScrollArea::PopupScrollArea(QWidget *parent) : QScrollArea(parent)
{
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

QSize PopupScrollArea::sizeHint() const
{
    ensurePolished();
    QWidget *w = widget();
    if (!w)
        return QScrollArea::sizeHint();
    if (QLayout *l = w->layout()) {
        l->invalidate();
        l->activate();
    }
    const QSize inner = w->sizeHint();
    const QMargins m = contentsMargins();
    const int fw = frameWidth() * 2;
    const int h = qMax(1, inner.height() + fw + m.top() + m.bottom() + 2);
    const int maxH = maximumHeight();
    int width = inner.width() + fw + m.left() + m.right();
    if (maxH > 0 && maxH < QWIDGETSIZE_MAX && h > maxH && verticalScrollBar())
        width += verticalScrollBar()->sizeHint().width();
    return QSize(width, h);
}

QSize PopupScrollArea::minimumSizeHint() const
{
    return QSize(0, sizeHint().height());
}

void PopupScrollArea::changeEvent(QEvent *event)
{
    QScrollArea::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::FontChange)
        updateGeometry();
}
