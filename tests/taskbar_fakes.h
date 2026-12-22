// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include "taskbarwindow.h"
#include "test.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPointer>
#include <QSaveFile>
#include <QStringList>

#include <functional>

class FakeCapture : public TaskbarCapture
{
public:
    using TaskbarCapture::TaskbarCapture;

    void start(const QSize &size) override { maxSize = size; }
    void requestFrame() override { ++requests; }

    QSize maxSize;
    int requests = 0;
};

class FakeWindow : public TaskbarWindow
{
public:
    explicit FakeWindow(const QString &appId, FakeWindow *parentWindow = nullptr)
        : m_appId(appId), m_parentWindow(parentWindow)
    {
    }

    QString appId() const override { return m_appId; }
    bool isReady() const override { return m_ready; }
    bool isActivated() const override { return m_activated; }
    bool isMinimized() const override { return m_minimized; }
    TaskbarWindow *parentWindow() const override { return m_parentWindow; }
    QString title() const override { return m_title; }
    QString identifier() const override { return {}; }

    void activate() override { calls << "activate"; }
    void setMaximized(bool maximized) override { calls << (maximized ? "maximize" : "demaximize"); }
    void minimize() override { calls << "minimize"; }
    void requestClose() override { calls << "close"; }
    TaskbarCapture *createCapture(QObject *parent) override
    {
        if (!capturable)
            return nullptr;
        capture = new FakeCapture(parent);
        return capture;
    }

    void setTitle(const QString &title) { m_title = title; emit changed(); }

    void setAppId(const QString &appId) { m_appId = appId; emit changed(); }
    void setReady(bool ready) { m_ready = ready; emit changed(); }
    void setActivated(bool activated) { m_activated = activated; emit changed(); }
    void setMinimized(bool minimized) { m_minimized = minimized; emit changed(); }
    void setParentWindow(FakeWindow *window) { m_parentWindow = window; emit changed(); }
    void close() { emit closed(); }

    bool here = true;
    bool capturable = false;
    QPointer<FakeCapture> capture; // the latest
    QStringList calls; // requests received

private:
    QString m_appId;
    QString m_title;
    QPointer<FakeWindow> m_parentWindow;
    bool m_ready = true;
    bool m_activated = false;
    bool m_minimized = false;
};

inline void writeEntry(const QString &path, const QByteArray &extra = {}, const QByteArray &exec = "true")
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile file(path);
    EXPECT(file.open(QIODevice::WriteOnly), "desktop file writable");
    file.write("[Desktop Entry]\nType=Application\nName=" + QFileInfo(path).completeBaseName().toUtf8()
               + "\nExec=" + exec + '\n' + extra);
    EXPECT(file.commit(), "desktop file written");
}

inline bool waitFor(const std::function<bool()> &condition, int timeoutMs = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeoutMs)
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
    return condition();
}
