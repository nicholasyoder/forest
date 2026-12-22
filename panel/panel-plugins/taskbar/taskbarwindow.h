// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARWINDOW_H
#define TASKBARWINDOW_H

#include <QImage>
#include <QObject>
#include <QSize>
#include <QString>

// Live images of a window. Ends when deleted.
class TaskbarCapture : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // maxSize: in physical pixels; frames are scaled down to fit.
    virtual void start(const QSize &maxSize) = 0;
    // One frame per request. The first may be requested right after start().
    virtual void requestFrame() = 0;

signals:
    void frameReady(const QImage &image);
    void frameUnchanged();
    void failed();
};

// What the taskbar needs of a window; ToplevelWindow is the real one,
// tests use a fake.
class TaskbarWindow : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    virtual QString appId() const = 0;
    virtual bool isReady() const = 0;
    virtual bool isActivated() const = 0;
    virtual bool isMinimized() const = 0;
    virtual TaskbarWindow *parentWindow() const = 0;
    virtual QString title() const = 0;
    // For WorkspaceTracker; may be empty.
    virtual QString identifier() const = 0;

    virtual void activate() = 0;
    virtual void setMaximized(bool maximized) = 0;
    virtual void minimize() = 0;
    virtual void requestClose() = 0;

    // Null if the window can't be captured.
    virtual TaskbarCapture *createCapture(QObject *parent) = 0;

signals:
    void changed();
    void closed();
};

#endif // TASKBARWINDOW_H
