// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbarpreview.h"

#include "popup.h"
#include "taskbarbutton.h"

#include <QGridLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>

namespace {

constexpr int hoverDelay = 450;
constexpr int firstFrameTimeout = 250;
constexpr int minFrameInterval = 250; // while the content changes
constexpr int maxFrameInterval = 1000;

} // namespace

TaskbarPreviewItem::TaskbarPreviewItem(TaskbarWindow *window, const QIcon &icon, const QSize &maxSize, qreal scale)
    : m_window(window), m_icon(icon), m_maxSize(maxSize), m_scale(scale), m_title(new TaskbarTitle(this)),
      m_image(new QLabel(this))
{
    setObjectName("taskbarPreviewItem");
    m_title->setObjectName("taskbarPreviewTitle");
    m_image->setObjectName("taskbarPreviewImage");
    m_image->setAlignment(Qt::AlignCenter);
    m_title->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_image->setAttribute(Qt::WA_TransparentForMouseEvents);

    auto *close = new QPushButton(QIcon::fromTheme(QStringLiteral("window-close")), {}, this);
    close->setObjectName("taskbarPreviewClose");
    close->setFocusPolicy(Qt::NoFocus);
    connect(close, &QPushButton::clicked, this, &TaskbarPreviewItem::closeClicked);

    auto *layout = new QGridLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->setColumnStretch(0, 1);
    layout->addWidget(m_title, 0, 0);
    layout->addWidget(close, 0, 1);
    layout->addWidget(m_image, 1, 0, 1, 2);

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

void TaskbarPreviewItem::start()
{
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
    if (hasImage())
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
    m_enabled = enabled;
    if (!enabled)
        close();
}

void TaskbarPreview::enter(TaskbarButton *button)
{
    if (!m_enabled || !button->isRunning() || (m_item && button == m_button))
        return;
    m_button = button;
    if (m_item)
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
    if (m_item) { // its popup stays until the new image is there
        m_item->disconnect(this);
        m_item->stop();
        if (!m_popup || !m_popup->isAncestorOf(m_item))
            m_item->deleteLater();
    }

    m_item = new TaskbarPreviewItem(m_button->target(), m_button->icon(), QSize(m_imageWidth, m_imageWidth * 5 / 8),
                                    m_button->devicePixelRatioF());
    connect(m_item, &TaskbarPreviewItem::imageResized, this, &TaskbarPreview::showPopup);
    connect(m_item, &TaskbarPreviewItem::clicked, this, [this] {
        if (TaskbarWindow *window = m_item->target())
            window->activate();
        close();
    });
    connect(m_item, &TaskbarPreviewItem::closeClicked, this, [this] {
        if (TaskbarWindow *window = m_item->target())
            window->requestClose();
        close();
    });
    m_closeTimer.start();
    m_item->start();
}

// Always a new popup: resizing or moving a visible one shows.
void TaskbarPreview::showPopup()
{
    if (m_popup && m_popup->isAncestorOf(m_item))
        m_item->setParent(nullptr);
    discardPopup();

    auto *layout = new QHBoxLayout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_item);
    m_popup = new popup(layout, m_button, CenteredOnWidget, false);
    m_popup->setObjectName("taskbarPreview");
    m_popup->installEventFilter(this);
    m_item->show(); // setParent() hid it
    m_popup->showpopup();
}

void TaskbarPreview::discardPopup()
{
    if (!m_popup)
        return;
    m_popup->removeEventFilter(this);
    m_popup->closepopup();
    m_popup->deleteLater(); // we may be inside one of its events
    m_popup = nullptr;
}

void TaskbarPreview::close()
{
    m_openTimer.stop();
    m_closeTimer.stop();
    m_button = nullptr;
    if (m_item) {
        m_item->disconnect(this);
        m_item->stop();
        m_item->deleteLater();
        m_item = nullptr;
    }
    discardPopup();
}

void TaskbarPreview::sync()
{
    if (m_item && (!m_button || !m_button->isRunning() || m_button->target() != m_item->target()))
        close();
}

// Not QCursor::pos(): on Wayland it goes stale once the pointer leaves our surfaces.
void TaskbarPreview::closeIfLeft()
{
    if (!(m_button && m_button->underMouse()) && !(m_popup && m_popup->underMouse()))
        close();
}

bool TaskbarPreview::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_popup && event->type() == QEvent::Hide)
        close(); // the popup closed itself
    return QObject::eventFilter(watched, event);
}
