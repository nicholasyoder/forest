// SPDX-License-Identifier: LGPL-3.0-or-later

#include "mountsservice.h"
#include "forestbus.h"
#include "giomountprovider.h"
#include "mountprovider.h"
#include "sshfsmountprovider.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDebug>
#include <QDir>
#include <QProcess>
#include <QProcessEnvironment>
#include <QUuid>

#include <qt6xdg/XdgDefaultApps>
#include <qt6xdg/XdgDesktopFile>

#include <algorithm>
#include <functional>

#ifdef signals
#undef signals
#endif
#include <gio/gio.h>

namespace {

constexpr int kLoginRemountDelayMs = 1500;
constexpr int kNetworkWaitTimeoutMs = 60000;

void launchWithToken(const QString &token, const std::function<void()> &start) {
    const QByteArray prev = qgetenv("XDG_ACTIVATION_TOKEN");
    const bool hadPrev = qEnvironmentVariableIsSet("XDG_ACTIVATION_TOKEN");
    if (!token.isEmpty())
        qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
    else
        qunsetenv("XDG_ACTIVATION_TOKEN");

    start();

    if (hadPrev)
        qputenv("XDG_ACTIVATION_TOKEN", prev);
    else
        qunsetenv("XDG_ACTIVATION_TOKEN");
}

} // namespace

struct MountsService::NetWait {
    GNetworkMonitor *monitor = nullptr;
    gulong signalId = 0;

    static void onNetworkChanged(GNetworkMonitor *, gboolean available, gpointer userData) {
        if (!available)
            return;
        auto *svc = static_cast<MountsService *>(userData);
        svc->cancelNetworkWait();
        svc->runLoginShareMounts();
    }
};

MountsService::MountsService(QObject *parent)
    : QObject(parent), m_netWait(std::make_unique<NetWait>()) {
    m_networkWaitTimeout.setSingleShot(true);
    m_networkWaitTimeout.setInterval(kNetworkWaitTimeoutMs);
    connect(&m_networkWaitTimeout, &QTimer::timeout, this, &MountsService::cancelNetworkWait);
}

MountsService::~MountsService() {
    cancelNetworkWait();
}

void MountsService::setup() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QLatin1String(forestbus::mounts.path), this,
            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)) {
        qCritical() << "Failed to register" << forestbus::mounts.path
                    << "on DBus:" << bus.lastError().message();
    }

    m_config.load();

    m_gioProvider = new GioMountProvider(this);
    addProvider(m_gioProvider);
    m_sshfsProvider = new SshfsMountProvider(this);
    addProvider(m_sshfsProvider);
    syncConfigToProviders();

    QTimer::singleShot(kLoginRemountDelayMs, this, &MountsService::runLoginRemounts);
}

void MountsService::addProvider(MountProvider *provider) {
    m_providers.append(provider);
    connect(provider, &MountProvider::itemsChanged, this, [this] {
        refreshRememberedDriveMetadata();
        emit itemsChanged();
    });
    connect(provider, &MountProvider::operationFinished, this, &MountsService::onOperationFinished);
}

MountProvider *MountsService::providerFor(const QString &id) const {
    for (MountProvider *p : m_providers) {
        if (id.startsWith(p->prefix()))
            return p;
    }
    return nullptr;
}

bool MountsService::findItem(const QString &id, mounts::MountItem *out) const {
    MountProvider *p = providerFor(id);
    if (!p)
        return false;
    const QList<mounts::MountItem> list = p->items();
    for (const mounts::MountItem &it : list) {
        if (it.id == id) {
            if (out)
                *out = it;
            return true;
        }
    }
    return false;
}

void MountsService::syncConfigToProviders() {
    if (m_gioProvider) {
        QSet<QString> uuids;
        uuids.reserve(m_config.remountDrives.size());
        for (const mounts::RemountDrive &drv : std::as_const(m_config.remountDrives))
            uuids.insert(drv.uuid);
        m_gioProvider->setConfig(uuids, m_config.shares);
    }
    if (m_sshfsProvider)
        m_sshfsProvider->setConfig(m_config.sshfsMounts);
}

void MountsService::refreshRememberedDriveMetadata() {
    if (m_config.remountDrives.isEmpty() || !m_gioProvider)
        return;

    bool changed = false;
    const QList<mounts::MountItem> live = m_gioProvider->items();
    for (const mounts::MountItem &it : live) {
        if (it.uuid.isEmpty())
            continue;
        if (mounts::RemountDrive *drv = m_config.findRemountDrive(it.uuid)) {
            if (!it.name.isEmpty() && drv->name != it.name) {
                drv->name = it.name;
                changed = true;
            }
            if (!it.icon.isEmpty() && drv->icon != it.icon) {
                drv->icon = it.icon;
                changed = true;
            }
        }
    }
    if (changed) {
        m_config.save();
        emit configChanged();
    }
}

void MountsService::runLoginRemounts() {
    // 1. Remount enabled local drives that are currently present.
    if (!m_config.remountDrives.isEmpty()) {
        QSet<QString> wanted;
        for (const mounts::RemountDrive &drv : std::as_const(m_config.remountDrives))
            wanted.insert(drv.uuid);

        for (MountProvider *p : std::as_const(m_providers)) {
            const QList<mounts::MountItem> list = p->items();
            for (const mounts::MountItem &it : list) {
                if (!it.uuid.isEmpty() && wanted.contains(it.uuid)
                    && !it.mounted && it.canMount && !it.busy) {
                    m_silentOps.insert(it.id);
                    m_opNames.insert(it.id, it.name);
                    p->mount(it.id);
                }
            }
        }
    }

    // 2. Mount saved network shares and SSHFS mounts marked for login once network is available.
    const bool hasLoginShares = std::any_of(
        m_config.shares.cbegin(), m_config.shares.cend(),
        [](const mounts::SavedShare &s) { return s.mountAtLogin; })
        || std::any_of(
            m_config.sshfsMounts.cbegin(), m_config.sshfsMounts.cend(),
            [](const mounts::SavedSshfs &s) { return s.mountAtLogin; });
    if (!hasLoginShares)
        return;

    GNetworkMonitor *netMon = g_network_monitor_get_default();
    if (!netMon || g_network_monitor_get_network_available(netMon)) {
        runLoginShareMounts();
        return;
    }

    m_netWait->monitor = netMon;
    m_netWait->signalId = g_signal_connect(
        netMon, "network-changed", G_CALLBACK(NetWait::onNetworkChanged), this);
    m_networkWaitTimeout.start();
}

void MountsService::runLoginShareMounts() {
    if (m_gioProvider) {
        for (const mounts::SavedShare &share : std::as_const(m_config.shares)) {
            if (!share.mountAtLogin)
                continue;
            const QString id = QStringLiteral("gio:saved:") + share.id;
            mounts::MountItem item;
            if (findItem(id, &item) && !item.mounted && item.canMount && !item.busy) {
                m_silentOps.insert(id);
                m_opNames.insert(id, item.name);
                m_gioProvider->mount(id);
            }
        }
    }

    if (m_sshfsProvider) {
        for (const mounts::SavedSshfs &entry : std::as_const(m_config.sshfsMounts)) {
            if (!entry.mountAtLogin)
                continue;
            const QString id = QStringLiteral("sshfs:saved:") + entry.id;
            mounts::MountItem item;
            if (findItem(id, &item) && !item.mounted && item.canMount && !item.busy) {
                m_silentOps.insert(id);
                m_opNames.insert(id, item.name);
                m_sshfsProvider->mount(id);
            }
        }
    }
}

void MountsService::cancelNetworkWait() {
    m_networkWaitTimeout.stop();
    if (m_netWait && m_netWait->monitor && m_netWait->signalId) {
        g_signal_handler_disconnect(m_netWait->monitor, m_netWait->signalId);
        m_netWait->signalId = 0;
        m_netWait->monitor = nullptr;
    }
}

QString MountsService::listItems() const {
    QList<mounts::MountItem> all;
    for (MountProvider *p : m_providers)
        all.append(p->items());

    // Local devices (OS volume first) before network shares, then mounted first, then name.
    std::stable_sort(all.begin(), all.end(), [](const mounts::MountItem &a, const mounts::MountItem &b) {
        if (a.isNetwork() != b.isNetwork())
            return !a.isNetwork();
        const bool aSys = a.kind == QLatin1String("system");
        const bool bSys = b.kind == QLatin1String("system");
        if (aSys != bSys)
            return aSys;
        if (a.mounted != b.mounted)
            return a.mounted;
        return a.name.localeAwareCompare(b.name) < 0;
    });

    return mounts::toJson(all);
}

QString MountsService::getConfig() const {
    return m_config.toJson();
}

bool MountsService::setDriveRemount(const QString &uuid, bool enabled,
                                    const QString &name, const QString &icon) {
    const QString trimmedUuid = uuid.trimmed();
    if (trimmedUuid.isEmpty())
        return false;

    mounts::MountsConfig next = m_config;
    if (enabled) {
        if (mounts::RemountDrive *existing = next.findRemountDrive(trimmedUuid)) {
            if (!name.isEmpty())
                existing->name = name;
            if (!icon.isEmpty())
                existing->icon = icon;
        } else {
            mounts::RemountDrive drv;
            drv.uuid = trimmedUuid;
            drv.name = name;
            drv.icon = icon;
            next.remountDrives.append(std::move(drv));
        }
    } else {
        next.remountDrives.removeIf([&trimmedUuid](const mounts::RemountDrive &d) {
            return d.uuid == trimmedUuid;
        });
    }

    if (!next.save())
        return false;

    m_config = std::move(next);
    syncConfigToProviders();
    emit configChanged();
    return true;
}

QString MountsService::setDriveMountPoint(const QString &id, const QString &mountPoint) {
    if (!m_gioProvider)
        return tr("Mounts provider is not available.");

    // Delayed reply keeps the event loop free so services-app's own polkit agent can authenticate.
    const bool asyncBus = calledFromDBus();
    QDBusMessage reqMsg;
    if (asyncBus) {
        reqMsg = message();
        setDelayedReply(true);
    }

    m_gioProvider->setMountPoint(id, mountPoint, [asyncBus, reqMsg](bool ok, const QString &error, bool cancelled) {
        if (!asyncBus)
            return;
        const QString result = ok ? QString()
                                  : (cancelled ? QStringLiteral("CANCELLED") : error);
        QDBusConnection::sessionBus().send(reqMsg.createReply(result));
    });
    return QString();
}

QString MountsService::saveShare(const QString &id, const QString &name,
                                 const QString &uri, bool mountAtLogin) {
    QString err;
    const QString normalizedUri = mounts::normalizeShareUri(uri, &err);
    if (normalizedUri.isEmpty()) {
        qWarning() << "MountsService::saveShare rejected URI:" << err;
        return QString();
    }

    const QString displayName = name.trimmed().isEmpty()
        ? mounts::defaultShareName(normalizedUri)
        : name.trimmed();

    mounts::MountsConfig next = m_config;
    QString targetId = id.trimmed();
    if (targetId.isEmpty()) {
        targetId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        mounts::SavedShare share;
        share.id = targetId;
        share.name = displayName;
        share.uri = normalizedUri;
        share.mountAtLogin = mountAtLogin;
        next.shares.append(std::move(share));
    } else {
        mounts::SavedShare *existing = next.findShare(targetId);
        if (!existing)
            return QString();
        existing->name = displayName;
        existing->uri = normalizedUri;
        existing->mountAtLogin = mountAtLogin;
    }

    if (!next.save())
        return QString();

    m_config = std::move(next);
    syncConfigToProviders();
    emit configChanged();
    return targetId;
}

bool MountsService::removeShare(const QString &id) {
    const QString trimmedId = id.trimmed();
    if (trimmedId.isEmpty())
        return false;

    mounts::MountsConfig next = m_config;
    const qsizetype removed = next.shares.removeIf([&trimmedId](const mounts::SavedShare &s) {
        return s.id == trimmedId;
    });
    if (removed == 0)
        return false;

    if (!next.save())
        return false;

    m_config = std::move(next);
    syncConfigToProviders();
    emit configChanged();
    return true;
}

QString MountsService::saveSshfsMount(const QString &id, const QString &name, const QString &host,
                                      int port, const QString &user, const QString &remotePath,
                                      const QString &mountPoint, bool mountAtLogin) {
    QString err;
    const QString normHost = mounts::normalizeSshfsHost(host, &err);
    if (normHost.isEmpty()) {
        qWarning() << "MountsService::saveSshfsMount rejected host:" << err;
        return QString();
    }
    if (port < 0 || port > 65535) {
        qWarning() << "MountsService::saveSshfsMount rejected port:" << port;
        return QString();
    }
    const QString normUser = mounts::normalizeSshfsUser(user, &err);
    if (!err.isEmpty()) {
        qWarning() << "MountsService::saveSshfsMount rejected user:" << err;
        return QString();
    }
    const QString normRemote = mounts::normalizeSshfsRemotePath(remotePath, &err);
    if (!err.isEmpty()) {
        qWarning() << "MountsService::saveSshfsMount rejected remotePath:" << err;
        return QString();
    }
    const QString normMountPoint = mounts::normalizeSshfsMountPoint(mountPoint, &err);
    if (normMountPoint.isEmpty()) {
        qWarning() << "MountsService::saveSshfsMount rejected mountPoint:" << err;
        return QString();
    }

    QString targetId = id.trimmed();
    for (const mounts::SavedSshfs &other : std::as_const(m_config.sshfsMounts)) {
        if (other.id != targetId && QDir::cleanPath(other.mountPoint) == normMountPoint) {
            qWarning() << "MountsService::saveSshfsMount rejected duplicate mountPoint:" << normMountPoint;
            return QString();
        }
    }

    const QString displayName = name.trimmed().isEmpty()
        ? mounts::defaultSshfsName(normHost, normRemote, normMountPoint)
        : name.trimmed();

    mounts::MountsConfig next = m_config;
    if (targetId.isEmpty()) {
        targetId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        mounts::SavedSshfs entry;
        entry.id = targetId;
        entry.name = displayName;
        entry.host = normHost;
        entry.port = port;
        entry.user = normUser;
        entry.remotePath = normRemote;
        entry.mountPoint = normMountPoint;
        entry.mountAtLogin = mountAtLogin;
        next.sshfsMounts.append(std::move(entry));
    } else {
        mounts::SavedSshfs *existing = next.findSshfs(targetId);
        if (!existing)
            return QString();
        existing->name = displayName;
        existing->host = normHost;
        existing->port = port;
        existing->user = normUser;
        existing->remotePath = normRemote;
        existing->mountPoint = normMountPoint;
        existing->mountAtLogin = mountAtLogin;
    }

    if (!next.save())
        return QString();

    m_config = std::move(next);
    syncConfigToProviders();
    emit configChanged();
    return targetId;
}

bool MountsService::removeSshfsMount(const QString &id) {
    const QString trimmedId = id.trimmed();
    if (trimmedId.isEmpty())
        return false;

    mounts::MountsConfig next = m_config;
    const qsizetype removed = next.sshfsMounts.removeIf([&trimmedId](const mounts::SavedSshfs &s) {
        return s.id == trimmedId;
    });
    if (removed == 0)
        return false;

    if (!next.save())
        return false;

    m_config = std::move(next);
    syncConfigToProviders();
    emit configChanged();
    return true;
}

void MountsService::mount(const QString &id) {
    MountProvider *p = providerFor(id);
    if (!p)
        return;
    mounts::MountItem item;
    if (findItem(id, &item))
        m_opNames.insert(id, item.name);
    p->mount(id);
}

void MountsService::unmount(const QString &id) {
    MountProvider *p = providerFor(id);
    if (!p)
        return;
    mounts::MountItem item;
    if (findItem(id, &item))
        m_opNames.insert(id, item.name);
    p->unmount(id);
}

void MountsService::eject(const QString &id) {
    MountProvider *p = providerFor(id);
    if (!p)
        return;
    mounts::MountItem item;
    if (findItem(id, &item))
        m_opNames.insert(id, item.name);
    p->eject(id);
}

void MountsService::open(const QString &id, const QString &activationToken) {
    mounts::MountItem item;
    if (!findItem(id, &item))
        return;

    if (item.mounted) {
        launchItem(item, activationToken);
        return;
    }

    if (item.canMount) {
        m_pendingOpen.insert(id, activationToken);
        mount(id);
    }
}

void MountsService::launchItem(const mounts::MountItem &item, const QString &activationToken) const {
    // Pass GVfs URIs directly for breadcrumbs/sidebar; SSHFS is a local FUSE mount so open mountPath.
    const bool preferUri = item.kind == QLatin1String("network") || item.kind == QLatin1String("device");
    const QString fmTarget = (preferUri && !item.uri.isEmpty())
        ? item.uri
        : (!item.mountPath.isEmpty() ? item.mountPath : item.uri);
    if (fmTarget.isEmpty())
        return;

    std::unique_ptr<XdgDesktopFile> fm(XdgDefaultApps::fileManager());
    if (fm) {
        launchWithToken(activationToken, [&] { fm->startDetached(fmTarget); });
        return;
    }

    const QString fallback = !item.mountPath.isEmpty() ? item.mountPath : item.uri;
    QProcess proc;
    proc.setProgram(QStringLiteral("xdg-open"));
    proc.setArguments({fallback});
    proc.setWorkingDirectory(QDir::homePath());
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (!activationToken.isEmpty())
        env.insert(QStringLiteral("XDG_ACTIVATION_TOKEN"), activationToken);
    else
        env.remove(QStringLiteral("XDG_ACTIVATION_TOKEN"));
    proc.setProcessEnvironment(env);
    proc.startDetached();
}

void MountsService::onOperationFinished(const QString &id, const QString &op, bool ok, const QString &error) {
    const QString name = m_opNames.take(id);
    const QString displayName = name.isEmpty() ? tr("Device") : name;
    const bool silent = m_silentOps.remove(id);

    if (op == QLatin1String("mount")) {
        const bool wantOpen = m_pendingOpen.contains(id);
        const QString token = m_pendingOpen.take(id);
        if (ok && wantOpen) {
            mounts::MountItem item;
            if (findItem(id, &item) && item.mounted)
                launchItem(item, token);
        } else if (!ok && !error.isEmpty()) {
            if (silent) {
                qWarning() << "Login remount failed for" << displayName << ":" << error;
            } else {
                sendNotification(tr("Could not mount %1").arg(displayName), error,
                                 QStringLiteral("dialog-error"));
            }
        }
    } else if (op == QLatin1String("unmount")) {
        if (!ok && !error.isEmpty()) {
            sendNotification(tr("Could not unmount %1").arg(displayName), error,
                             QStringLiteral("dialog-error"));
        }
    } else if (op == QLatin1String("eject")) {
        if (ok) {
            sendNotification(tr("Safe to remove"),
                             tr("%1 can now be safely removed.").arg(displayName),
                             QStringLiteral("media-eject"));
        } else if (!error.isEmpty()) {
            sendNotification(tr("Could not eject %1").arg(displayName), error,
                             QStringLiteral("dialog-error"));
        }
    }

    emit operationFinished(id, op, ok, error);
}

void MountsService::sendNotification(const QString &summary, const QString &body, const QString &icon) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("/org/freedesktop/Notifications"),
        QStringLiteral("org.freedesktop.Notifications"),
        QStringLiteral("Notify"));
    msg << QStringLiteral("Forest") << quint32(0) << icon << summary << body
        << QStringList() << QVariantMap() << qint32(5000);
    QDBusConnection::sessionBus().asyncCall(msg);
}
