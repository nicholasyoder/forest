// SPDX-License-Identifier: LGPL-3.0-or-later

#include "paneltooltip.h"

#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QWindow>

#include "menuanchor.h"
#include "panelanchor.h"
#include "popupscale.h"

namespace {

constexpr int showDelay = 450;
constexpr int warmTime = 300;
constexpr int maximumWidth = 400;

bool isTransientTo(const QWindow *window, const QWindow *ancestor)
{
    while (window && window != ancestor)
        window = window->transientParent();
    return window;
}

} // namespace

PanelTooltip::PanelTooltip(QObject *parent) : QObject(parent), label(new QLabel)
{
    window.setWindowFlags(Qt::ToolTip | Qt::WindowDoesNotAcceptFocus | Qt::WindowTransparentForInput);
    window.setAttribute(Qt::WA_TranslucentBackground);
    window.setAttribute(Qt::WA_ShowWithoutActivating);
    label->setObjectName("panelTooltip");
    auto *layout = new QHBoxLayout(&window);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(label);

    showTimer.setSingleShot(true);
    showTimer.setInterval(showDelay);
    connect(&showTimer, &QTimer::timeout, this, &PanelTooltip::showTip);
    warmTimer.setSingleShot(true);
    warmTimer.setInterval(warmTime);
    qApp->installEventFilter(this);
}

bool PanelTooltip::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::Enter:
    case QEvent::ToolTip:
    case QEvent::ToolTipChange: {
        auto *widget = qobject_cast<QWidget *>(watched);
        if (!widget || !isPanelWidget(widget))
            break;
        if (event->type() == QEvent::ToolTip)
            return true; // Qt would show its own
        if (event->type() == QEvent::Enter)
            enter(widget);
        else if (widget == target)
            updateText();
        else if (!target && widget->underMouse())
            enter(widget);
        break;
    }
    case QEvent::Leave:
    case QEvent::Hide:
        if (watched == target)
            leave();
        break;
    case QEvent::MouseButtonPress: // stays away until the pointer comes back
        if (target)
            hideTip();
        break;
    case QEvent::Show: // a popup opened by a timer or hotkey
        if (target && watched->isWindowType() && watched != window.windowHandle()
            && isTransientTo(static_cast<QWindow *>(watched), target->window()->windowHandle()))
            hideTip();
        break;
    default:
        break;
    }
    return QObject::eventFilter(watched, event);
}

void PanelTooltip::enter(QWidget *widget)
{
    if (widget->toolTip().isEmpty())
        return;
    const bool now = window.isVisible() || warmTimer.isActive();
    hideTip();
    setTarget(widget);
    if (now)
        showTip();
    else
        showTimer.start();
}

void PanelTooltip::leave()
{
    if (window.isVisible())
        warmTimer.start();
    hideTip();
    setTarget(nullptr);
}

void PanelTooltip::setTarget(QWidget *widget)
{
    if (target)
        disconnect(target, &QObject::destroyed, this, nullptr);
    target = widget;
    if (target) { // its Hide event doesn't always come
        connect(target, &QObject::destroyed, this, [this] {
            target = nullptr;
            hideTip();
        });
    }
}

void PanelTooltip::hideTip()
{
    showTimer.stop();
    window.hide();
}

void PanelTooltip::updateText()
{
    if (target->toolTip().isEmpty()) {
        hideTip();
        setTarget(nullptr);
        return;
    }
    if (!window.isVisible())
        return;
    // Moving a visible popup shows, so it's only replaced when the text no longer fits.
    const QSize size = window.size();
    setText(target->toolTip());
    const QSize needed = window.sizeHint();
    if (needed.width() > size.width() || needed.height() != size.height()) {
        window.hide();
        showTip();
    }
}

void PanelTooltip::setText(const QString &text)
{
    const int maxW = popupscale::px(maximumWidth);
    label->setWordWrap(false);
    label->setMinimumWidth(0);
    label->setText(text);
    label->ensurePolished();
    if (label->sizeHint().width() > maxW) {
        label->setWordWrap(true);
        label->setMinimumWidth(maxW);
    }
}

bool PanelTooltip::panelPopupOpen() const
{
    if (QApplication::activePopupWidget())
        return true;
    const QWindow *panel = target->window()->windowHandle();
    for (const QWindow *other : QGuiApplication::topLevelWindows()) {
        if (other != panel && other != window.windowHandle() && other->isVisible() && isTransientTo(other, panel))
            return true;
    }
    return false;
}

void PanelTooltip::showTip()
{
    if (!target || panelPopupOpen())
        return;
    setText(target->toolTip());
    window.adjustSize();
    window.winId();
    QWindow *handle = window.windowHandle();
    handle->setTransientParent(target->window()->windowHandle());
    const PanelAnchor anchor = panelAnchor(target, CenteredOnWidget);
    handle->setProperty("_q_waylandPopupAnchorRect", anchor.rect);
    handle->setProperty("_q_waylandPopupAnchor", QVariant::fromValue(anchor.anchor));
    handle->setProperty("_q_waylandPopupGravity", QVariant::fromValue(anchor.gravity));
    handle->setProperty("_q_waylandPopupConstraintAdjustment", uint(menuanchor::SlideX | menuanchor::SlideY));
    window.show();
}
