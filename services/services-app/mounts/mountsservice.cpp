// SPDX-License-Identifier: LGPL-3.0-or-later

#include "mountsservice.h"
#include "giomountprovider.h"
#include "mountprovider.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDebug>
#include <QDir>
#include <QProcess>
#include <QProcessEnvironment>

#include <qt6xdg/XdgDefaultApps>
#include <qt6xdg/XdgDesktopFile>

#include <algorithm>
#include <memory>

namespace {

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

MountsService::MountsService(QObject *parent) : QObject(parent) {}

MountsService::~MountsService() = default;

void MountsService::setup() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QLatin1String(mounts::dbus_path), this,
            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)) {
        qCritical() << "Failed to register" << mounts::dbus_path
                    << "on DBus:" << bus.lastError().message();
    }

    addProvider(new GioMountProvider(this));
}

void MountsService::addProvider(MountProvider *provider) {
    m_providers.append(provider);
    connect(provider, &MountProvider::itemsChanged, this, &MountsService::itemsChanged);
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
    // Pass GVfs URIs to the file manager directly so pcmanfm-qt shows native breadcrumbs/sidebar state.
    const bool preferUri = item.isNetwork() || item.kind == QLatin1String("device");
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

    if (op == QLatin1String("mount")) {
        const bool wantOpen = m_pendingOpen.contains(id);
        const QString token = m_pendingOpen.take(id);
        if (ok && wantOpen) {
            mounts::MountItem item;
            if (findItem(id, &item) && item.mounted)
                launchItem(item, token);
        } else if (!ok && !error.isEmpty()) {
            sendNotification(tr("Could not mount %1").arg(displayName), error,
                             QStringLiteral("dialog-error"));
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
