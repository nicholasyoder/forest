// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbarpreview.h"

#include "popup.h"
#include "popupscale.h"
#include "taskbarbutton.h"

#include <QBoxLayout>
#include <QGraphicsDropShadowEffect>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>

#include <algorithm>

namespace {

constexpr int hoverDelay = 450;
constexpr int closedWindowDelay = 2000; // the popup may shrink away from the pointer
constexpr int firstFrameTimeout = 250;
constexpr int minFrameInterval = 250; // while the content changes
constexpr int maxFrameInterval = 1000;
constexpr int minImageWidth = 120; // rather a list than smaller images
constexpr int screenMargin = 40;   // also has to cover the popup's own frame

} // namespace

TaskbarPreviewItem::TaskbarPreviewItem(TaskbarWindow *window, const QIcon &icon, const QSize &maxSize, qreal scale)
    : m_window(window), m_icon(icon), m_maxSize(maxSize), m_scale(scale), m_title(new TaskbarTitle(this))
{
    const bool row = maxSize.isEmpty();
    setObjectName("taskbarPreviewItem");
    setProperty("view", row ? QStringLiteral("list") : QStringLiteral("strip"));
    setProperty("hover", false);
    setProperty("alone", false);
    m_title->setObjectName("taskbarPreviewTitle");
    m_title->setAttribute(Qt::WA_TransparentForMouseEvents);

    auto *close = new QPushButton(QIcon::fromTheme(QStringLiteral("window-close")), {}, this);
    close->setObjectName("taskbarPreviewClose");
    close->setFocusPolicy(Qt::NoFocus);
    connect(close, &QPushButton::clicked, this, &TaskbarPreviewItem::closeClicked);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto *header = new QHBoxLayout;
    header->setSpacing(0);
    layout->addLayout(header);
    if (row) {
        m_rowIcon = new TaskbarIcon(this);
        m_rowIcon->setObjectName("taskbarPreviewIcon");
        m_rowIcon->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_rowIcon->setIcon(icon);
        header->addWidget(m_rowIcon);
    } else {
        m_image = new QLabel(this);
        m_image->setObjectName("taskbarPreviewImage");
        m_image->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_image->setAlignment(Qt::AlignCenter);
        layout->addWidget(m_image, 1);
        // So the image stands out from a similar background. QSS can't do shadows,
        // but its margins have to leave room for this one.
        auto *shadow = new QGraphicsDropShadowEffect(m_image);
        shadow->setBlurRadius(popupscale::px(14));
        shadow->setOffset(0, 0);
        shadow->setColor(QColor(0, 0, 0, 150));
        m_image->setGraphicsEffect(shadow);
    }
    header->addWidget(m_title, 1);
    header->addWidget(close);

    connect(window, &TaskbarWindow::changed, this, &TaskbarPreviewItem::updateTitle);
    updateTitle();

    m_firstFrameTimer.setSingleShot(true);
    m_firstFrameTimer.setInterval(firstFrameTimeout);
    connect(&m_firstFrameTimer, &QTimer::timeout, this, &TaskbarPreviewItem::showIcon);
    m_frameTimer.setSingleShot(true);
    m_frameTimer.setInterval(minFrameInterval);
    connect(&m_frameTimer, &QTimer::timeout, this, [this] { m_capture->requestFrame(); });
}

void TaskbarPreviewItem::updateTitle()
{
    m_title->setTitle(m_window->title());
}

void TaskbarPreviewItem::setIconSize(const QSize &size)
{
    m_iconSize = size;
    if (m_rowIcon)
        m_rowIcon->setIconSize(size);
}

int TaskbarPreviewItem::imageMargins() const
{
    ensurePolished(); // the QSS box ends up in the contents margins
    m_image->ensurePolished();
    const QMargins margins = contentsMargins() + m_image->contentsMargins();
    return margins.left() + margins.right();
}

void TaskbarPreviewItem::setAlone(bool alone)
{
    setStyleProperties(this, {{"alone", alone}});
}

void TaskbarPreviewItem::start()
{
    if (!m_image)
        return;
    m_capture = m_window ? m_window->createCapture(this) : nullptr;
    if (!m_capture) {
        showIcon();
        return;
    }
    connect(m_capture, &TaskbarCapture::frameReady, this, &TaskbarPreviewItem::showFrame);
    connect(m_capture, &TaskbarCapture::frameUnchanged, this, [this] { scheduleFrame(true); });
    connect(m_capture, &TaskbarCapture::failed, this, &TaskbarPreviewItem::showIcon);
    m_firstFrameTimer.start();
    m_capture->start((QSizeF(m_maxSize) * m_scale).toSize());
    m_capture->requestFrame();
}

void TaskbarPreviewItem::stop()
{
    m_firstFrameTimer.stop();
    m_frameTimer.stop();
    delete m_capture;
    m_capture = nullptr;
}

void TaskbarPreviewItem::showIcon()
{
    if (isReady())
        return; // the last frame is better
    ensurePolished(); // for iconSize
    setPixmap(m_icon.pixmap(m_iconSize.boundedTo(m_maxSize), m_scale));
}

void TaskbarPreviewItem::showFrame(const QImage &frame)
{
    if (frame.isNull())
        return;
    m_firstFrameTimer.stop();
    const bool unchanged = frame == m_lastFrame;
    scheduleFrame(unchanged);
    if (unchanged)
        return;
    m_lastFrame = frame;
    QPixmap pixmap = QPixmap::fromImage(frame);
    pixmap.setDevicePixelRatio(m_scale);
    setPixmap(pixmap);
}

void TaskbarPreviewItem::setPixmap(const QPixmap &pixmap)
{
    m_image->setPixmap(pixmap);
    const QSize size = pixmap.deviceIndependentSize().toSize();
    if (size == m_imageSize)
        return;
    m_imageSize = size;
    emit imageResized();
}

// Throttled; the compositor also holds a request until something is damaged.
void TaskbarPreviewItem::scheduleFrame(bool unchanged)
{
    m_frameTimer.start(unchanged ? qMin(m_frameTimer.interval() * 2, maxFrameInterval) : minFrameInterval);
}

void TaskbarPreviewItem::enterEvent(QEnterEvent *)
{
    setStyleProperties(this, {{"hover", true}});
}

void TaskbarPreviewItem::leaveEvent(QEvent *)
{
    setStyleProperties(this, {{"hover", false}});
}

// There's no leave event when its popup is replaced.
void TaskbarPreviewItem::hideEvent(QHideEvent *event)
{
    setStyleProperties(this, {{"hover", false}});
    QFrame::hideEvent(event);
}

void TaskbarPreviewItem::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint()))
        emit clicked();
}

TaskbarPreview::TaskbarPreview(QObject *parent) : QObject(parent)
{
    m_openTimer.setSingleShot(true);
    m_openTimer.setInterval(hoverDelay);
    connect(&m_openTimer, &QTimer::timeout, this, &TaskbarPreview::open);
    m_closeTimer.setInterval(hoverDelay);
    connect(&m_closeTimer, &QTimer::timeout, this, &TaskbarPreview::closeIfLeft);
}

TaskbarPreview::~TaskbarPreview()
{
    close();
}

void TaskbarPreview::setEnabled(bool enabled)
{
    if (enabled == m_enabled)
        return;
    m_enabled = enabled;
    close();
}

void TaskbarPreview::enter(TaskbarButton *button)
{
    if (!opensFor(button->windows().size()) || (isOpen() && button == m_button))
        return;
    m_button = button;
    if (isOpen())
        open();
    else
        m_openTimer.start();
}

void TaskbarPreview::leave()
{
    m_openTimer.stop();
}

void TaskbarPreview::open()
{
    if (!m_button || !m_button->isRunning())
        return;
    for (TaskbarPreviewItem *item : std::as_const(m_items))
        releaseItem(item); // their popup stays until the new images are there
    m_items.clear();
    m_closeTimer.start(hoverDelay);
    showWindows(m_button->windows());
}

void TaskbarPreview::showWindows(const QList<TaskbarWindow *> &windows)
{
    QList<TaskbarPreviewItem *> old = std::exchange(m_items, {});
    // Never grows while open: that would restart every capture.
    const int width = fittingImageWidth(windows.size());
    const bool resize = old.isEmpty() || width < m_fittedWidth;
    if (resize)
        m_fittedWidth = width;

    QList<TaskbarPreviewItem *> added;
    for (TaskbarWindow *window : windows) {
        const auto it = std::find_if(old.cbegin(), old.cend(),
                                     [window](TaskbarPreviewItem *item) { return item->target() == window; });
        if (!resize && it != old.cend()) {
            m_items.append(*it);
            old.erase(it);
        } else {
            m_items.append(createItem(window));
            added.append(m_items.last());
        }
    }
    for (TaskbarPreviewItem *item : std::as_const(old))
        releaseItem(item);
    for (TaskbarPreviewItem *item : std::as_const(m_items))
        item->setAlone(m_items.size() == 1);

    for (TaskbarPreviewItem *item : std::as_const(added))
        item->start();
    if (added.isEmpty() || m_fittedWidth == 0)
        showPopup(); // no first image to wait for
}

TaskbarPreviewItem *TaskbarPreview::createItem(TaskbarWindow *window)
{
    auto *item = new TaskbarPreviewItem(window, m_button->icon(), QSize(m_fittedWidth, m_fittedWidth * 5 / 8),
                                        m_button->devicePixelRatioF());
    connect(item, &TaskbarPreviewItem::imageResized, this, &TaskbarPreview::showPopup);
    connect(item, &TaskbarPreviewItem::clicked, this, [this, item] { activateWindow(item); });
    connect(item, &TaskbarPreviewItem::closeClicked, this, [this, item] { closeWindow(item); });
    return item;
}

void TaskbarPreview::releaseItem(TaskbarPreviewItem *item)
{
    item->disconnect(this);
    item->stop();
    if (!m_popup || !m_popup->isAncestorOf(item))
        item->deleteLater(); // otherwise goes with the popup
}

QSize TaskbarPreview::available() const
{
    const int margin = popupscale::px(screenMargin);
    QSize size = m_button->screen()->size() - QSize(margin, margin);
    const QWidget *panel = m_button->window();
    if (panelOrientation(panelEdge(panel)) == Qt::Vertical)
        size.rwidth() -= panel->width();
    else
        size.rheight() -= panel->height();
    return size;
}

int TaskbarPreview::fittingImageWidth(int count) const
{
    if (!m_enabled)
        return 0;
    const int scaledWidth = popupscale::px(m_imageWidth);
    const int scaledMin = popupscale::px(minImageWidth);
    const TaskbarPreviewItem probe(m_button->windows().first(), {}, QSize(1, 1), 1);
    const int itemWidth = available().width() / count;
    const int imageWidth = qMin(scaledWidth, itemWidth - probe.imageMargins());
    return itemWidth < probe.minimumWidth() || imageWidth < qMin(scaledWidth, scaledMin) ? 0 : imageWidth;
}

// Always a new popup: resizing or moving a visible one shows.
void TaskbarPreview::showPopup()
{
    if (!std::all_of(m_items.cbegin(), m_items.cend(), [](TaskbarPreviewItem *item) { return item->isReady(); }))
        return;
    for (TaskbarPreviewItem *item : std::as_const(m_items))
        item->setParent(nullptr);
    discardPopup();

    auto *layout = new QVBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(createContents());
    m_popup = new popup(layout, m_button, CenteredOnWidget, false);
    m_popup->setObjectName("taskbarPreview");
    m_popup->installEventFilter(this);
    m_popup->showpopup();
}

QWidget *TaskbarPreview::createContents()
{
    const bool list = m_fittedWidth == 0;
    auto *contents = new QWidget;
    auto *layout = new QBoxLayout(list ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, contents);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    for (TaskbarPreviewItem *item : std::as_const(m_items)) {
        layout->addWidget(item);
        item->show(); // setParent() hid it
        const QList<QWidget *> widgets = QList<QWidget *>{item} + item->findChildren<QWidget *>();
        for (QWidget *widget : widgets)
            widget->ensurePolished(); // sized before it's shown
    }
    const QSize size = contents->sizeHint();
    const int maxHeight = available().height();
    if (!list || size.height() <= maxHeight)
        return contents;

    auto *scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(contents);
    contents->setAutoFillBackground(false); // setWidget() turned it on
    scroll->viewport()->setAutoFillBackground(false);
    scroll->setFixedSize(size.width() + scroll->verticalScrollBar()->sizeHint().width(), maxHeight);
    return scroll;
}

void TaskbarPreview::discardPopup()
{
    if (!m_popup)
        return;
    m_popup->removeEventFilter(this);
    m_popup->disconnect(this);
    m_popup->closepopup();
    m_popup->deleteLater(); // we may be inside one of its events
    m_popup = nullptr;
}

void TaskbarPreview::close()
{
    m_openTimer.stop();
    m_closeTimer.stop();
    m_button = nullptr;
    for (TaskbarPreviewItem *item : std::as_const(m_items))
        releaseItem(item);
    m_items.clear();
    discardPopup();
}

void TaskbarPreview::sync()
{
    if (!isOpen())
        return;
    const QList<TaskbarWindow *> windows = m_button ? m_button->windows() : QList<TaskbarWindow *>();
    QList<TaskbarWindow *> shown;
    for (const TaskbarPreviewItem *item : std::as_const(m_items))
        shown.append(item->target());
    if (windows == shown)
        return;
    if (std::none_of(windows.cbegin(), windows.cend(), [&shown](TaskbarWindow *w) { return shown.contains(w); }))
        close();
    else
        showWindows(windows);
}

// Not QCursor::pos(): on Wayland it goes stale once the pointer leaves our surfaces.
void TaskbarPreview::closeIfLeft()
{
    m_closeTimer.setInterval(hoverDelay);
    if (!(m_button && m_button->underMouse()) && !(m_popup && m_popup->underMouse()))
        close();
}

bool TaskbarPreview::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_popup && event->type() == QEvent::Hide)
        close(); // the popup closed itself
    return QObject::eventFilter(watched, event);
}

void TaskbarPreview::activateWindow(TaskbarPreviewItem *item)
{
    const QPointer<TaskbarWindow> window = item->target();
    close();
    if (window)
        window->activate();
}

void TaskbarPreview::closeWindow(TaskbarPreviewItem *item)
{
    const QPointer<TaskbarWindow> window = item->target();
    if (m_items.size() == 1)
        close();
    else
        m_closeTimer.start(closedWindowDelay);
    if (window)
        window->requestClose();
}
