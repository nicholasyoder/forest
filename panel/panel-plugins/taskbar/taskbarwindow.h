// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TASKBARWINDOW_H
#define TASKBARWINDOW_H

#include <QObject>
#include <QString>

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

signals:
    void changed();
    void closed();
};

#endif // TASKBARWINDOW_H
