// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARPREVIEW_H
#define TASKBARPREVIEW_H

#include "taskbarwindow.h"

#include <QFrame>
#include <QIcon>
#include <QImage>
#include <QPointer>
#include <QTimer>

class QLabel;
class TaskbarButton;
class TaskbarTitle;
class popup;

// One window in a preview popup: title, close button and live image. Knows
// nothing of its popup, so several can share one.
class TaskbarPreviewItem : public QFrame
{
    Q_OBJECT
    // The placeholder's, for themes.
    Q_PROPERTY(QSize iconSize READ iconSize WRITE setIconSize)

public:
    // icon: shown until (or instead of) a live image. maxSize: the image's, in
    // logical pixels. scale: device pixel ratio to capture for.
    TaskbarPreviewItem(TaskbarWindow *window, const QIcon &icon, const QSize &maxSize, qreal scale);

    TaskbarWindow *target() const { return m_window; } // null once it's gone

    // Capture, with the first imageResized() following soon or right away.
    void start();
    void stop();
    bool hasImage() const { return !m_imageSize.isEmpty(); }

    QSize iconSize() const { return m_iconSize; }
    void setIconSize(const QSize &size) { m_iconSize = size; }

signals:
    // The first image, or one of a different size: time to (re)build the popup.
    void imageResized();
    void clicked();
    void closeClicked();

protected:
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void updateTitle();
    void showIcon();
    void showFrame(const QImage &frame);
    void setPixmap(const QPixmap &pixmap);
    void scheduleFrame(bool unchanged);

    QPointer<TaskbarWindow> m_window;
    QIcon m_icon;
    QSize m_maxSize;
    qreal m_scale;
    QSize m_iconSize{120, 120};

    TaskbarTitle *m_title;
    QLabel *m_image;
    QSize m_imageSize;

    TaskbarCapture *m_capture = nullptr;
    QTimer m_firstFrameTimer;
    QTimer m_frameTimer;
    QImage m_lastFrame;
};

// The popup shown when hovering a running button. Stays open while the pointer
// is on the button or the popup, and switches at once to other buttons.
class TaskbarPreview : public QObject
{
    Q_OBJECT

public:
    explicit TaskbarPreview(QObject *parent = nullptr);
    ~TaskbarPreview() override;

    void setEnabled(bool enabled);
    // Maximum width; the height is limited to 5/8 of it.
    void setImageWidth(int width) { m_imageWidth = width; }

    void enter(TaskbarButton *button);
    void leave();
    void close();
    // Closes if the button stands for something else by now.
    void sync();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void open();
    void showPopup();
    void discardPopup();
    void closeIfLeft();

    bool m_enabled = true;
    int m_imageWidth = 250;
    QTimer m_openTimer;
    QTimer m_closeTimer; // runs while open
    QPointer<TaskbarButton> m_button;
    QPointer<TaskbarPreviewItem> m_item; // set while open; m_popup may still hold the previous one
    QPointer<popup> m_popup;
};

#endif // TASKBARPREVIEW_H
