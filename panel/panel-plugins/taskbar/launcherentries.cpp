// SPDX-License-Identifier: LGPL-3.0-or-later

#include "launcherentries.h"

#include "taskbarmodel.h"

#include <QDBusArgument>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QVariantMap>

#include <cmath>
#include <optional>

namespace {

const QLatin1String unityName("com.canonical.Unity");
const QLatin1String entryInterface("com.canonical.Unity.LauncherEntry");
const QLatin1String uriPrefix("application://");
const QLatin1String desktopSuffix(".desktop");

// The input is untrusted.
constexpr qsizetype maxIdLength = 255;
constexpr qsizetype maxAppsPerSender = 32;
constexpr qint64 maxCount = 1'000'000;

QDBusMessage busCall(const QString &method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.DBus"), QStringLiteral("/org/freedesktop/DBus"),
                                          QStringLiteral("org.freedesktop.DBus"), method);
}

// count is specified as int64, but some apps send other integer types.
std::optional<qint64> toCount(const QVariant &value)
{
    switch (value.typeId()) {
    case QMetaType::Short:
    case QMetaType::UShort:
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::LongLong:
        return qBound(qint64(0), value.toLongLong(), maxCount);
    case QMetaType::ULongLong:
        return qint64(qMin(value.toULongLong(), quint64(maxCount)));
    default:
        return std::nullopt;
    }
}

void readBool(const QVariantMap &map, const char *name, bool &out)
{
    const QVariant value = map.value(QLatin1String(name));
    if (value.typeId() == QMetaType::Bool)
        out = value.toBool();
}

} // namespace

LauncherEntries::LauncherEntries(const QDBusConnection &bus, QObject *parent) : QObject(parent), m_bus(bus)
{
    m_watcher.setConnection(m_bus);
    m_watcher.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, &LauncherEntries::removeSender);
    m_bus.connect(QString(), QString(), entryInterface, QStringLiteral("Update"), this,
                  SLOT(onUpdate(QDBusMessage)));
}

void LauncherEntries::setModel(TaskbarModel *model)
{
    m_model = model;
    if (model)
        connect(model, &TaskbarModel::appsChanged, this, &LauncherEntries::resolve);
    resolve();
}

void LauncherEntries::acquireName()
{
    m_bus.asyncCall(busCall(QStringLiteral("RequestName")) << QString(unityName) << 0u);
}

void LauncherEntries::releaseName()
{
    m_bus.asyncCall(busCall(QStringLiteral("ReleaseName")) << QString(unityName));
}

LauncherState LauncherEntries::state(const QString &key) const
{
    LauncherState state;
    qint64 count = 0;
    quint64 latest = 0;
    for (const auto &apps : m_senders) {
        for (const Entry &entry : apps) {
            if (entry.key != key)
                continue;
            if (entry.countVisible)
                count = qMin(count + entry.count, maxCount);
            state.urgent |= entry.urgent;
            if (entry.progressVisible && entry.progressUpdate >= latest) {
                latest = entry.progressUpdate;
                state.progress = qRound(entry.progress * 100);
            }
        }
    }
    state.count = int(count);
    return state;
}

void LauncherEntries::onUpdate(const QDBusMessage &message)
{
    const QString sender = message.service();
    if (sender.isEmpty() || message.signature() != QLatin1String("sa{sv}"))
        return;
    const QString uri = message.arguments().at(0).toString();
    if (!uri.startsWith(uriPrefix))
        return;
    QString appId = uri.sliced(uriPrefix.size());
    if (appId.endsWith(desktopSuffix))
        appId.chop(desktopSuffix.size());
    if (appId.isEmpty() || appId.size() > maxIdLength || appId.contains(QLatin1Char('/')))
        return;

    const bool newSender = !m_senders.contains(sender);
    auto &apps = m_senders[sender];
    if (!apps.contains(appId) && apps.size() >= maxAppsPerSender)
        return;
    const Entry old = apps.value(appId);
    Entry entry = old;

    const QVariantMap map = qdbus_cast<QVariantMap>(message.arguments().at(1));
    if (const auto count = toCount(map.value(QStringLiteral("count"))))
        entry.count = *count;
    const QVariant progress = map.value(QStringLiteral("progress"));
    if (progress.typeId() == QMetaType::Double && std::isfinite(progress.toDouble()))
        entry.progress = qBound(0.0, progress.toDouble(), 1.0);
    readBool(map, "count-visible", entry.countVisible);
    readBool(map, "progress-visible", entry.progressVisible);
    readBool(map, "urgent", entry.urgent);
    if (map.contains(QStringLiteral("progress")) || map.contains(QStringLiteral("progress-visible")))
        entry.progressUpdate = ++m_updates;

    entry.key = keyFor(appId);
    apps.insert(appId, entry);
    if (newSender)
        watch(sender);
    if (!(entry == old))
        emit changed();
}

QString LauncherEntries::keyFor(const QString &appId) const
{
    return m_model ? m_model->keyForAppId(appId) : QString();
}

void LauncherEntries::resolve()
{
    for (auto &apps : m_senders) {
        for (auto it = apps.begin(); it != apps.end(); ++it)
            it->key = keyFor(it.key());
    }
    emit changed();
}

void LauncherEntries::watch(const QString &sender)
{
    m_watcher.addWatchedService(sender);
    // It may have left before the watch was in place.
    auto *call = new QDBusPendingCallWatcher(m_bus.asyncCall(busCall(QStringLiteral("NameHasOwner")) << sender), this);
    connect(call, &QDBusPendingCallWatcher::finished, this, [this, sender, call] {
        const QDBusPendingReply<bool> reply = *call;
        if (reply.isValid() && !reply.value())
            removeSender(sender);
        call->deleteLater();
    });
}

void LauncherEntries::removeSender(const QString &sender)
{
    m_watcher.removeWatchedService(sender);
    if (m_senders.remove(sender))
        emit changed();
}
