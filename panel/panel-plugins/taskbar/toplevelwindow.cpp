// SPDX-License-Identifier: LGPL-3.0-or-later

#include "toplevelwindow.h"

#include "taskbarmodel.h"
#include "toplevelcapture.h"
#include "topleveltracker.h"

namespace {

class WindowCapture : public TaskbarCapture
{
public:
    WindowCapture(ExtForeignToplevelHandle *handle, QObject *parent) : TaskbarCapture(parent), m_capture(handle)
    {
        connect(&m_capture, &ToplevelCapture::frameReady, this, &TaskbarCapture::frameReady);
        connect(&m_capture, &ToplevelCapture::frameUnchanged, this, &TaskbarCapture::frameUnchanged);
        connect(&m_capture, &ToplevelCapture::failed, this, &TaskbarCapture::failed);
    }

    void start(const QSize &maxSize) override
    {
        m_capture.setMaxSize(maxSize);
        m_capture.start();
    }
    void requestFrame() override { m_capture.requestFrame(); }

private:
    ToplevelCapture m_capture;
};

} // namespace

ToplevelWindow::ToplevelWindow(ForeignToplevelHandle *handle) : TaskbarWindow(handle), m_handle(handle)
{
    connect(handle, &ForeignToplevelHandle::changed, this, &TaskbarWindow::changed);
    connect(handle, &ForeignToplevelHandle::closed, this, &TaskbarWindow::closed);
}

ToplevelWindow *ToplevelWindow::forHandle(ForeignToplevelHandle *handle)
{
    auto *window = handle->findChild<ToplevelWindow *>(Qt::FindDirectChildrenOnly);
    return window ? window : new ToplevelWindow(handle);
}

TaskbarWindow *ToplevelWindow::parentWindow() const
{
    ForeignToplevelHandle *parent = m_handle->parentToplevel();
    return parent ? forHandle(parent) : nullptr;
}

void ToplevelWindow::setMaximized(bool maximized)
{
    if (maximized)
        m_handle->setMaximized();
    else
        m_handle->unsetMaximized();
}

TaskbarCapture *ToplevelWindow::createCapture(QObject *parent)
{
    ExtForeignToplevelHandle *handle = m_handle->extHandle();
    return handle && ToplevelCapture::isSupported() ? new WindowCapture(handle, parent) : nullptr;
}

void trackToplevels(ToplevelTracker *tracker, TaskbarModel *model)
{
    ToplevelCapture::preload(); // binds asynchronously; must be ready by the first preview
    const auto add = [model](ForeignToplevelHandle *handle) {
        model->addWindow(ToplevelWindow::forHandle(handle));
    };
    for (ForeignToplevelHandle *handle : tracker->toplevels())
        add(handle);
    QObject::connect(tracker, &ToplevelTracker::toplevelAdded, model, add);
}
