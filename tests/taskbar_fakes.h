// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include "taskbarwindow.h"
#include "test.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QSaveFile>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>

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

// One <bookmark>; used is a day of January 2026, app is {name, exec} as GLib writes it.
inline QByteArray bookmark(const QString &href, int used, const QString &name, const QString &exec,
                           const QByteArray &extra = {})
{
    const QString time = QStringLiteral("2026-01-%1T10:00:00.123456Z").arg(used, 2, 10, QLatin1Char('0'));
    return QStringLiteral("<bookmark href=\"%1\" added=\"%2\" modified=\"%2\" visited=\"%2\">"
                          "<info><metadata owner=\"http://freedesktop.org\"><bookmark:applications>"
                          "<bookmark:application name=\"%3\" exec=\"%4\" modified=\"%2\" count=\"1\"/>"
                          "</bookmark:applications>")
               .arg(href.toHtmlEscaped(), time, name.toHtmlEscaped(), exec.toHtmlEscaped())
               .toUtf8()
        + extra + "</metadata></info></bookmark>\n";
}

inline QByteArray xbel(const QByteArray &bookmarks)
{
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<xbel version=\"1.0\""
           " xmlns:bookmark=\"http://www.freedesktop.org/standards/desktop-bookmarks\">\n"
        + bookmarks + "</xbel>\n";
}

inline void writeFile(const QString &path, const QByteArray &data = "x")
{
    QDir().mkpath(QFileInfo(path).path());
    QSaveFile file(path);
    EXPECT(file.open(QIODevice::WriteOnly), "file writable");
    file.write(data);
    EXPECT(file.commit(), "file written");
}

inline QString href(const QString &path)
{
    return QString::fromLatin1(QUrl::fromLocalFile(path).toEncoded());
}

inline bool waitFor(const std::function<bool()> &condition, int timeoutMs = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < timeoutMs)
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
    return condition();
}

// A dbus-daemon of the test's own; never the user's session bus.
class PrivateBus
{
public:
    PrivateBus()
    {
        m_daemon.start("dbus-daemon", {"--session", "--nofork", "--print-address=1"});
        waitFor([this] { return m_daemon.waitForReadyRead(100) || m_daemon.canReadLine(); });
        address = QString::fromUtf8(m_daemon.readLine().trimmed());
        EXPECT(!address.isEmpty(), "private bus started");
    }

    ~PrivateBus()
    {
        for (const QString &name : std::as_const(m_names))
            QDBusConnection::disconnectFromBus(name);
        m_daemon.terminate();
        m_daemon.waitForFinished();
    }

    QDBusConnection connection(const QString &name)
    {
        m_names << name;
        return QDBusConnection::connectToBus(address, name);
    }

    static void disconnect(const QString &name) { QDBusConnection::disconnectFromBus(name); }

    // As an app reports its launcher entry.
    static void report(const QDBusConnection &app, const QString &uri, const QVariantMap &properties)
    {
        QDBusMessage signal = QDBusMessage::createSignal("/some/app", "com.canonical.Unity.LauncherEntry", "Update");
        signal << uri << properties;
        app.send(signal);
    }

    QString address;

private:
    QProcess m_daemon;
    QStringList m_names;
};
