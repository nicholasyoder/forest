// SPDX-License-Identifier: LGPL-3.0-or-later

#include "toplevelwindow.h"

#include "taskbarmodel.h"
#include "topleveltracker.h"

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

void trackToplevels(ToplevelTracker *tracker, TaskbarModel *model)
{
    const auto add = [model](ForeignToplevelHandle *handle) {
        model->addWindow(ToplevelWindow::forHandle(handle));
    };
    for (ForeignToplevelHandle *handle : tracker->toplevels())
        add(handle);
    QObject::connect(tracker, &ToplevelTracker::toplevelAdded, model, add);
}
