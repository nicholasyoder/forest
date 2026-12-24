// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QElapsedTimer>
#include <QHash>
#include <QVariantMap>

#include <functional>

namespace foresttest {

inline void processFor(int ms) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 10);
}

// For things that must happen; returns as soon as they do.
inline bool waitFor(const std::function<bool()> &condition, int timeoutMs = 5000) {
    QElapsedTimer timer;
    timer.start();
    while (!condition()) {
        if (timer.elapsed() > timeoutMs)
            return false;
        processFor(5);
    }
    return true;
}

// An app or daemon on its own connection, so it has its own bus name and can "exit".
// Code under test must only call it asynchronously: both live in one thread.
class FakePeer {
public:
    explicit FakePeer(const QString &name)
        : m_name(name), m_bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, name)) {}
    ~FakePeer() { exit(); }

    QDBusConnection &bus() { return m_bus; }

    void exit() {
        m_bus = QDBusConnection(QString());
        QDBusConnection::disconnectFromBus(m_name);
    }

private:
    QString m_name;
    QDBusConnection m_bus;
};

// Serves `properties` and `replies`, and records every method call.
class FakeObject : public QDBusVirtualObject {
public:
    QVariantMap properties;
    QHash<QString, QVariantList> replies; // by method; others get an empty reply
    QHash<QString, QDBusError::ErrorType> errors;
    QList<QPair<QString, QVariantList>> calls; // excluding GetAll

    int count(const QString &method) const {
        int n = 0;
        for (const auto &call : calls)
            n += call.first == method;
        return n;
    }

    QString introspect(const QString &) const override { return {}; }

    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override {
        const QString method = message.member();
        if (method == QLatin1String("GetAll")) {
            connection.send(message.createReply(QVariant(properties)));
            return true;
        }
        calls.append({method, message.arguments()});
        if (errors.contains(method))
            connection.send(message.createErrorReply(errors.value(method), QStringLiteral("fake")));
        else
            connection.send(message.createReply(replies.value(method)));
        return true;
    }
};

} // namespace foresttest
