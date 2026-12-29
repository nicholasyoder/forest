// SPDX-License-Identifier: LGPL-3.0-or-later

#include "undobar.h"

#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QToolButton>
#include <algorithm>

#include "fstyleloader.h"

namespace {
constexpr int kUndoTickMs = 40;
}

UndoBar::UndoBar(QWidget *parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("undoBar"));
    setAttribute(Qt::WA_Hover);

    m_layout = new QHBoxLayout(this);
    updateLayoutMetrics();

    m_label = new QLabel(this);
    m_label->setObjectName(QStringLiteral("undoLabel"));
    m_label->setWordWrap(true);
    m_layout->addWidget(m_label, 1);

    m_undoButton = new QPushButton(tr("&Undo"), this);
    m_undoButton->setObjectName(QStringLiteral("undoButton"));
    m_undoButton->setCursor(Qt::PointingHandCursor);
    m_undoButton->installEventFilter(this);
    m_layout->addWidget(m_undoButton);

    m_dismissButton = new QToolButton(this);
    m_dismissButton->setObjectName(QStringLiteral("undoDismissButton"));
    m_dismissButton->setAutoRaise(true);
    m_dismissButton->setCursor(Qt::PointingHandCursor);
    m_dismissButton->setToolTip(tr("Dismiss"));
    m_dismissButton->setAccessibleName(tr("Dismiss"));
    m_dismissButton->installEventFilter(this);
    updateDismissIcon();
    m_layout->addWidget(m_dismissButton);

    m_tickTimer = new QTimer(this);
    m_tickTimer->setInterval(kUndoTickMs);
    connect(m_tickTimer, &QTimer::timeout, this, &UndoBar::onTick);
    connect(m_undoButton, &QPushButton::clicked, this, [this] {
        dismiss();
        emit undoRequested();
    });
    connect(m_dismissButton, &QToolButton::clicked, this, &UndoBar::dismiss);

    hide();
}

void UndoBar::showMessage(const QString &text, int durationMs)
{
    m_label->setText(text);
    m_durationMs = std::max(1000, durationMs);
    m_remainingMs = m_durationMs;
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

void UndoBar::dismiss()
{
    m_tickTimer->stop();
    m_remainingMs = 0;
    hide();
}

void UndoBar::enterEvent(QEnterEvent *event)
{
    QFrame::enterEvent(event);
    m_hovered = true;
    updatePauseState();
}

void UndoBar::leaveEvent(QEvent *event)
{
    QFrame::leaveEvent(event);
    m_hovered = false;
    updatePauseState();
}

void UndoBar::hideEvent(QHideEvent *event)
{
    m_tickTimer->stop();
    QFrame::hideEvent(event);
}

void UndoBar::changeEvent(QEvent *event)
{
    QFrame::changeEvent(event);
    if (event->type() == QEvent::StyleChange)
        updateLayoutMetrics();
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange)
        updateDismissIcon();
}

bool UndoBar::eventFilter(QObject *watched, QEvent *event)
{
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

void UndoBar::paintEvent(QPaintEvent *event)
{
    QFrame::paintEvent(event);
    if (m_remainingMs <= 0 || m_durationMs <= 0)
        return;

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const qreal fraction = std::clamp(qreal(m_remainingMs) / qreal(m_durationMs), 0.0, 1.0);
    const qreal s = fstyleloader::uiScale();
    const qreal inset = 10.0 * s;
    const qreal barHeight = std::max<qreal>(2.0, 3.0 * s);
    const qreal barRadius = barHeight / 2.0;
    const QRectF track(inset, height() - barHeight - 2.0 * s,
                       std::max<qreal>(0.0, width() - inset * 2.0), barHeight);
    const QRectF fill(track.left(), track.top(), track.width() * fraction, track.height());

    QColor trackColor = palette().color(QPalette::Mid);
    trackColor.setAlpha(90);
    p.setPen(Qt::NoPen);
    p.setBrush(trackColor);
    p.drawRoundedRect(track, barRadius, barRadius);

    QColor barColor = palette().color(QPalette::Highlight);
    barColor.setAlpha(isPaused() ? 130 : 230);
    p.setBrush(barColor);
    p.drawRoundedRect(fill, barRadius, barRadius);
}

bool UndoBar::hasChildFocus() const
{
    QWidget *fw = QApplication::focusWidget();
    return fw && (fw == this || isAncestorOf(fw));
}

void UndoBar::updateDismissIcon()
{
    const QIcon icon = QIcon::fromTheme(QStringLiteral("window-close"));
    if (!icon.isNull()) {
        m_dismissButton->setIcon(icon);
        m_dismissButton->setText({});
    } else {
        m_dismissButton->setIcon({});
        m_dismissButton->setText(QStringLiteral("×"));
    }
}

void UndoBar::updatePauseState()
{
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

void UndoBar::onTick()
{
    m_remainingMs -= static_cast<int>(m_stepTimer.restart());
    if (m_remainingMs <= 0) {
        dismiss();
        return;
    }
    update();
}

void UndoBar::updateLayoutMetrics()
{
    if (!m_layout)
        return;
    m_layout->setContentsMargins(fstyleloader::scalePx(12), fstyleloader::scalePx(8),
                                 fstyleloader::scalePx(10), fstyleloader::scalePx(11));
    m_layout->setSpacing(fstyleloader::scalePx(8));
}
