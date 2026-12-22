// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbarbutton.h"

#include "panelanchor.h"

#include <QApplication>
#include <QEvent>
#include <QGridLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QProgressBar>
#include <QStyle>

namespace {

QString edgeName(Qt::Edge edge)
{
    switch (edge) {
    case Qt::TopEdge:    return QStringLiteral("top");
    case Qt::LeftEdge:   return QStringLiteral("left");
    case Qt::RightEdge:  return QStringLiteral("right");
    case Qt::BottomEdge: break;
    }
    return QStringLiteral("bottom");
}

Qt::Alignment sideAlignment(Qt::Edge side)
{
    switch (side) {
    case Qt::TopEdge:    return Qt::AlignTop | Qt::AlignHCenter;
    case Qt::LeftEdge:   return Qt::AlignLeft | Qt::AlignVCenter;
    case Qt::RightEdge:  return Qt::AlignRight | Qt::AlignVCenter;
    case Qt::BottomEdge: break;
    }
    return Qt::AlignBottom | Qt::AlignHCenter;
}

// Only the side, so it spans the button.
Qt::Alignment edgeAlignment(Qt::Edge side)
{
    switch (side) {
    case Qt::TopEdge:    return Qt::AlignTop;
    case Qt::LeftEdge:   return Qt::AlignLeft;
    case Qt::RightEdge:  return Qt::AlignRight;
    case Qt::BottomEdge: break;
    }
    return Qt::AlignBottom;
}

Qt::Alignment cornerAlignment(Qt::Corner corner)
{
    const bool top = corner == Qt::TopLeftCorner || corner == Qt::TopRightCorner;
    const bool left = corner == Qt::TopLeftCorner || corner == Qt::BottomLeftCorner;
    return (top ? Qt::AlignTop : Qt::AlignBottom) | (left ? Qt::AlignLeft : Qt::AlignRight);
}

// QSS matches property selectors only when polishing, and a child's rules can
// depend on the widget's properties.
void repolish(QWidget *widget)
{
    const QList<QWidget *> widgets = QList<QWidget *>{widget} + widget->findChildren<QWidget *>();
    for (QWidget *w : widgets) {
        if (!w->testAttribute(Qt::WA_WState_Polished))
            continue; // happens when first shown
        w->style()->unpolish(w);
        w->style()->polish(w);
        QEvent event(QEvent::StyleChange); // applies changed margins and padding
        QApplication::sendEvent(w, &event);
    }
}

} // namespace

void setStyleProperties(QWidget *widget, std::initializer_list<std::pair<const char *, QVariant>> properties)
{
    bool changed = false;
    for (const auto &[name, value] : properties) {
        if (widget->property(name) == value)
            continue;
        widget->setProperty(name, value);
        changed = true;
    }
    if (changed)
        repolish(widget);
}

TaskbarIcon::TaskbarIcon(QWidget *parent) : QFrame(parent) {}

void TaskbarIcon::setIcon(const QIcon &icon)
{
    m_icon = icon;
    update();
}

void TaskbarIcon::setIconSize(const QSize &size)
{
    if (size == m_size)
        return;
    m_size = size;
    updateGeometry();
    update();
}

QSize TaskbarIcon::sizeHint() const
{
    ensurePolished(); // the QSS box ends up in the contents margins
    return m_size.grownBy(contentsMargins());
}

void TaskbarIcon::paintEvent(QPaintEvent *event)
{
    QFrame::paintEvent(event);
    QRect rect(QPoint(), m_size);
    rect.moveCenter(contentsRect().center());
    QPainter painter(this);
    m_icon.paint(&painter, rect);
}

TaskbarTitle::TaskbarTitle(QWidget *parent) : QLabel(parent)
{
    setTextFormat(Qt::PlainText);
    setIndent(0); // QLabel adds one when QSS gives it a frame
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
}

void TaskbarTitle::setTitle(const QString &title)
{
    if (title == m_title)
        return;
    m_title = title;
    elide();
}

void TaskbarTitle::elide()
{
    const QString text = fontMetrics().elidedText(m_title, Qt::ElideRight, contentsRect().width());
    setText(text == QChar(0x2026) ? QString() : text); // a lone ellipsis is just clutter
}

void TaskbarTitle::resizeEvent(QResizeEvent *event)
{
    QLabel::resizeEvent(event);
    elide();
}

void TaskbarTitle::changeEvent(QEvent *event)
{
    QLabel::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::FontChange)
        elide();
}

TaskbarIndicator::TaskbarIndicator(QWidget *parent) : QFrame(parent)
{
    // Keeps the size hint out of the button's; aligned items are still placed by it.
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
}

TaskbarButton::TaskbarButton(QWidget *parent)
    : QFrame(parent), m_layout(new QGridLayout(this)), m_icon(new TaskbarIcon(this)),
      m_title(new TaskbarTitle(this)), m_indicator(new TaskbarIndicator(this)), m_progress(new QProgressBar(this)),
      m_badge(new QLabel(this))
{
    setObjectName("taskbarButton");
    setMouseTracking(true); // to notice a drag whose release never came
    m_icon->setObjectName("taskbarIcon");
    m_title->setObjectName("taskbarTitle");
    m_indicator->setObjectName("taskbarIndicator");
    m_progress->setObjectName("taskbarProgress");
    m_badge->setObjectName("taskbarBadge");
    for (QWidget *child : {static_cast<QWidget *>(m_icon), static_cast<QWidget *>(m_title),
                           static_cast<QWidget *>(m_indicator), static_cast<QWidget *>(m_progress),
                           static_cast<QWidget *>(m_badge)})
        child->setAttribute(Qt::WA_TransparentForMouseEvents);

    // The indicator and progress bar overlay the whole button, the badge just the icon.
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(0);
    m_layout->addWidget(m_icon, 0, 0);
    m_layout->addWidget(m_title, 0, 1);
    m_layout->addWidget(m_indicator, 0, 0, 1, 2, sideAlignment(m_indicatorSide));
    m_layout->addWidget(m_progress, 0, 0, 1, 2, edgeAlignment(m_indicatorSide));
    m_layout->addWidget(m_badge, 0, 0, cornerAlignment(m_badgeCorner));
    m_progress->setTextVisible(false);
    m_progress->setRange(0, 100);
    m_badge->setTextFormat(Qt::PlainText);
    // Neither may change the button's size.
    m_progress->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_badge->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_progress->hide();
    m_badge->hide();

    setProperty("hover", false);
    setProperty("pressed", false);
    setEdge(Qt::BottomEdge);
    setGrouped(false);
    setState({});
}

void TaskbarButton::setTarget(TaskbarWindow *window)
{
    if (window == m_target)
        return;
    if (m_target)
        m_target->disconnect(this);
    m_target = window;
    if (m_target)
        connect(m_target, &TaskbarWindow::changed, this, &TaskbarButton::updateTitle);
    updateTitle();
}

void TaskbarButton::updateTitle()
{
    m_title->setTitle(m_target ? m_target->title() : QString());
}

void TaskbarButton::setState(const TaskbarButtonState &state)
{
    setStyleProperties(this, {
        {"pinned", state.pinned},
        {"running", state.running},
        {"active", state.active},
        {"minimized", state.minimized},
        {"elsewhere", state.elsewhere},
        {"urgent", state.urgent},
        {"windows", state.windows > 1 ? QStringLiteral("many") : QString::number(state.windows)},
    });
    m_badge->setText(state.count > 99 ? QStringLiteral("99+") : QString::number(state.count));
    m_badge->setVisible(state.count > 0);
    if (state.progress >= 0)
        m_progress->setValue(state.progress);
    m_progress->setVisible(state.progress >= 0);
    updateTitleVisible();
}

void TaskbarButton::setEdge(Qt::Edge edge)
{
    setStyleProperties(this, {{"edge", edgeName(edge)}});
}

void TaskbarButton::setGrouped(bool grouped)
{
    setStyleProperties(this, {{"layout", grouped ? QStringLiteral("grouped") : QStringLiteral("labelled")}});
    updateTitleVisible();
}

void TaskbarButton::updateTitleVisible()
{
    const bool visible = isRunning() && property("layout") == QLatin1String("labelled");
    m_title->setVisible(visible);
    m_layout->setColumnStretch(0, visible ? 0 : 1); // centres the icon
    m_layout->setColumnStretch(1, visible ? 1 : 0);
    updateGeometry();
}

void TaskbarButton::setMaximumTitledWidth(int width)
{
    if (width == m_maximumTitledWidth)
        return;
    m_maximumTitledWidth = width;
    updateGeometry();
}

QSize TaskbarButton::sizeHint() const
{
    QSize size = QFrame::sizeHint();
    if (!m_title->isHidden())
        size.setWidth(qMax(minimumSizeHint().width(), m_maximumTitledWidth));
    return size;
}

void TaskbarButton::setIndicatorSide(Qt::Edge side)
{
    if (side == m_indicatorSide)
        return;
    m_indicatorSide = side;
    m_layout->setAlignment(m_indicator, sideAlignment(side));
    m_layout->setAlignment(m_progress, edgeAlignment(side));
    const bool vertical = side == Qt::LeftEdge || side == Qt::RightEdge;
    m_progress->setOrientation(vertical ? Qt::Vertical : Qt::Horizontal);
}

void TaskbarButton::setBadgeCorner(Qt::Corner corner)
{
    if (corner == m_badgeCorner)
        return;
    m_badgeCorner = corner;
    m_layout->setAlignment(m_badge, cornerAlignment(corner));
}

void TaskbarButton::enterEvent(QEnterEvent *)
{
    setStyleProperties(this, {{"hover", true}});
    emit entered();
}

void TaskbarButton::leaveEvent(QEvent *)
{
    setStyleProperties(this, {{"hover", false}});
    cancelDrag(); // Qt delays this event while a button is held, so the grab is gone
    emit left();
}

void TaskbarButton::mousePressEvent(QMouseEvent *event)
{
    cancelDrag();
    setStyleProperties(this, {{"pressed", true}});
    if (event->buttons() != event->button())
        return; // another button was already down
    m_drag = event->button() == Qt::LeftButton ? Drag::Armed : Drag::None;
    m_pressPos = event->position().toPoint();
}

void TaskbarButton::mouseMoveEvent(QMouseEvent *event)
{
    if (!(event->buttons() & Qt::LeftButton)) {
        cancelDrag(); // missed the release
        return;
    }
    const QPoint pos = event->position().toPoint();
    if (m_drag == Drag::Armed && (pos - m_pressPos).manhattanLength() >= QApplication::startDragDistance())
        m_drag = Drag::Active;
    if (m_drag == Drag::Active)
        emit dragMoved(mapToParent(pos));
}

void TaskbarButton::cancelDrag()
{
    if (m_drag != Drag::Active)
        return;
    m_drag = Drag::Cancelled;
    setStyleProperties(this, {{"pressed", false}});
    emit dragEnded(false);
}

void TaskbarButton::mouseReleaseEvent(QMouseEvent *event)
{
    setStyleProperties(this, {{"pressed", false}});
    const Drag drag = m_drag;
    if (event->button() == Qt::LeftButton)
        m_drag = Drag::None;
    if (drag == Drag::Active)
        emit dragEnded(true);
    if (drag == Drag::Active || drag == Drag::Cancelled)
        return;
    if (!rect().contains(event->position().toPoint()))
        return;
    if (event->button() == Qt::LeftButton)
        emit clicked();
    else if (event->button() == Qt::MiddleButton)
        emit middleClicked();
    else if (event->button() == Qt::RightButton && isRunning())
        emit menuRequested();
    else
        event->ignore();
}
