// SPDX-License-Identifier: LGPL-3.0-or-later

#include "systray.h"
#include "trayicon.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDebug>

namespace {

constexpr char kWatcherService[] = "org.kde.StatusNotifierWatcher";
constexpr char kWatcherPath[] = "/StatusNotifierWatcher";
constexpr char kWatcherInterface[] = "org.kde.StatusNotifierWatcher";

QBoxLayout::Direction direction(Qt::Orientation orientation)
{
    return orientation == Qt::Vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
}

} // namespace

systray::systray(Qt::Orientation orientation, QWidget *parent) : QWidget(parent)
{
    mainLayout = new QBoxLayout(direction(orientation), this);
    mainLayout->setContentsMargins(QMargins(0,0,0,0));
    mainLayout->setSpacing(0);

    // services-app (owns the watcher) may load after panel-app; retry when it appears.
    auto *watcherAppeared = new QDBusServiceWatcher(kWatcherService, QDBusConnection::sessionBus(),
        QDBusServiceWatcher::WatchForRegistration, this);
    connect(watcherAppeared, &QDBusServiceWatcher::serviceRegistered, this, &systray::registerHost);

    registerHost();
}

systray::~systray() = default;

void systray::onPanelEdgeChanged(Qt::Edge, Qt::Orientation orientation)
{
    mainLayout->setDirection(direction(orientation));
}

void systray::registerHost()
{
    if (hostRegistered)
        return;

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.interface()->isServiceRegistered(kWatcherService))
        return;

    hostRegistered = true;
    QDBusMessage registerMsg = QDBusMessage::createMethodCall(kWatcherService, kWatcherPath, kWatcherInterface,
                                                              "RegisterStatusNotifierHost");
    registerMsg << bus.baseService();
    bus.asyncCall(registerMsg);

    bus.connect(kWatcherService, kWatcherPath, kWatcherInterface,
        "StatusNotifierItemRegistered", this, SLOT(addItem(QString)));
    bus.connect(kWatcherService, kWatcherPath, kWatcherInterface,
        "StatusNotifierItemUnregistered", this, SLOT(removeItem(QString)));

    QDBusMessage getMsg = QDBusMessage::createMethodCall(kWatcherService, kWatcherPath,
                                                         "org.freedesktop.DBus.Properties", "Get");
    getMsg << QString::fromLatin1(kWatcherInterface) << QStringLiteral("RegisteredStatusNotifierItems");
    auto *watcher = new QDBusPendingCallWatcher(bus.asyncCall(getMsg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *watcher) {
        watcher->deleteLater();
        const QDBusPendingReply<QDBusVariant> reply = *watcher;
        if (reply.isError()) {
            qWarning() << "systray: reading registered items failed:" << reply.error().message();
            return;
        }
        for (const QString &identifier : reply.value().variant().toStringList())
            addItem(identifier);
    });
}

void systray::addItem(const QString &identifier)
{
    if (tIcons.contains(identifier))
        return;

    // identifier is "busName+path" - bus names never contain '/', so
    // everything up to the first one is the service and everything from it
    // onward (itself included) is the object path.
    const int slashIndex = identifier.indexOf('/');
    if (slashIndex < 0)
        return;

    const QString service = identifier.left(slashIndex);
    const QString path = identifier.mid(slashIndex);

    trayicon *icon = new trayicon(service, path);
    tIcons.insert(identifier, icon);
    mainLayout->addWidget(icon);
}

void systray::removeItem(const QString &identifier)
{
    if (trayicon *icon = tIcons.take(identifier)) {
        icon->hide();
        icon->deleteLater();
    }
}
