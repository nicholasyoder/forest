// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef TOPLEVELWINDOW_H
#define TOPLEVELWINDOW_H

#include "foreigntoplevelhandle.h"
#include "taskbarwindow.h"

class TaskbarModel;
class ToplevelTracker;

// TaskbarWindow over a ForeignToplevelHandle, which owns it.
class ToplevelWindow : public TaskbarWindow
{
    Q_OBJECT

public:
    // Created on first use.
    static ToplevelWindow *forHandle(ForeignToplevelHandle *handle);

    ForeignToplevelHandle *handle() const { return m_handle; }

    QString appId() const override { return m_handle->appId(); }
    bool isReady() const override { return m_handle->isReady(); }
    bool isActivated() const override { return m_handle->isActivated(); }
    bool isMinimized() const override { return m_handle->isMinimized(); }
    TaskbarWindow *parentWindow() const override;
    QString title() const override { return m_handle->title(); }
    QString identifier() const override { return m_handle->identifier(); }

    void activate() override { m_handle->activate(); }
    void setMaximized(bool maximized) override;
    void minimize() override { m_handle->setMinimized(); }
    void requestClose() override { m_handle->requestClose(); }
    TaskbarCapture *createCapture(QObject *parent) override;

private:
    explicit ToplevelWindow(ForeignToplevelHandle *handle);

    ForeignToplevelHandle *m_handle;
};

// Feeds the tracker's current and future windows to the model.
void trackToplevels(ToplevelTracker *tracker, TaskbarModel *model);

#endif // TOPLEVELWINDOW_H
