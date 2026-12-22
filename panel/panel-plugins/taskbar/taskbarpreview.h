// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARPREVIEW_H
#define TASKBARPREVIEW_H

#include "panelanchor.h"
#include "taskbarwindow.h"

#include <QFrame>
#include <QIcon>
#include <QImage>
#include <QList>
#include <QPointer>
#include <QTimer>

class QLabel;
class QScrollArea;
class TaskbarButton;
class TaskbarIcon;
class TaskbarTitle;
class popup;

// One window in the preview popup: its title and close button with a live
// image, or an icon when it's a list row. Knows nothing of its popup. QSS sees
// the properties view (strip/list), hover and selected.
class TaskbarPreviewItem : public QFrame
{
    Q_OBJECT
    // The row's icon, or the image's placeholder; for themes.
    Q_PROPERTY(QSize iconSize READ iconSize WRITE setIconSize)

public:
    // icon: shown until (or instead of) a live image. maxSize: the image's, in
    // logical pixels; empty for a list row. scale: device pixel ratio to capture for.
    TaskbarPreviewItem(TaskbarWindow *window, const QIcon &icon, const QSize &maxSize, qreal scale);

    TaskbarWindow *target() const { return m_window; } // null once it's gone

    // Capture, with the first imageResized() following soon or right away.
    // Nothing to do for a list row.
    void start();
    void stop();
    bool isReady() const { return !m_image || m_imageSize.isValid(); }
    // Width the theme adds around the image.
    int imageMargins() const;

    bool isSelected() const { return property("selected").toBool(); }
    void setSelected(bool selected);

    QSize iconSize() const { return m_iconSize; }
    void setIconSize(const QSize &size);

signals:
    // The first image, or one of a different size: time to (re)build the popup.
    void imageResized();
    void clicked();
    void closeClicked();

protected:
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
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
    TaskbarIcon *m_rowIcon = nullptr; // list rows only
    QLabel *m_image = nullptr;        // the others
    QSize m_imageSize;

    TaskbarCapture *m_capture = nullptr;
    QTimer m_firstFrameTimer;
    QTimer m_frameTimer;
    QImage m_lastFrame;
};

// The popup with a button's windows, side by side or as a list if images are
// off or don't fit. Opened by hovering, it stays while the pointer is on the
// button or the popup, and switches at once to other buttons. Pinned, it has the
// keyboard and stays until dismissed.
class TaskbarPreview : public QObject
{
    Q_OBJECT

public:
    explicit TaskbarPreview(QObject *parent = nullptr);
    ~TaskbarPreview() override;

    // Off: no images, and only opens pinned.
    void setEnabled(bool enabled);
    // Maximum width; the height is limited to 5/8 of it.
    void setImageWidth(int width) { m_imageWidth = width; }

    void enter(TaskbarButton *button);
    void leave();
    // Opens it pinned, or pins it if it's open.
    void pin(TaskbarButton *button);
    // For clicks on button: closes what's pinned to it. True if that was the
    // case, or if this click's press already did it.
    bool dismiss(TaskbarButton *button);
    void close();
    // Follows the button's windows; closes if it has none of the ones shown.
    void sync();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool isOpen() const { return !m_items.isEmpty(); }
    void open();
    void showWindows(const QList<TaskbarWindow *> &windows);
    TaskbarPreviewItem *createItem(TaskbarWindow *window);
    void releaseItem(TaskbarPreviewItem *item);
    // Room for the popup's contents.
    QSize available() const;
    // For each of count images side by side; 0 if they'd get too small.
    int fittingImageWidth(int count) const;
    void showPopup();
    QWidget *createContents();
    void discardPopup();
    void closeIfLeft();

    void handleKey(QKeyEvent *event);
    int selectedIndex() const;
    void select(int index);
    void activateWindow(TaskbarPreviewItem *item);
    void closeWindow(TaskbarPreviewItem *item);

    bool m_enabled = true;
    int m_imageWidth = 250;
    bool m_pinned = false;
    QTimer m_openTimer;
    QTimer m_closeTimer; // runs while open and not pinned
    QPointer<TaskbarButton> m_button;
    QList<TaskbarPreviewItem *> m_items; // set while open; m_popup may still hold the previous ones
    int m_fittedWidth = 0;               // of the images; 0 for a list
    QPointer<popup> m_popup;
    QPointer<QScrollArea> m_scroll; // only for a list that's too long

    PressCloseGuard m_pressGuard;
    QPointer<TaskbarButton> m_dismissedButton; // while m_pressGuard is active
};

#endif // TASKBARPREVIEW_H
