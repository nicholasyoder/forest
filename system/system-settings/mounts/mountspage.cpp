// SPDX-License-Identifier: LGPL-3.0-or-later

#include "mountspage.h"
#include "drivedialog.h"
#include "sharedialog.h"

#include "settingsrow.h"
#include "xdgactivation.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDir>
#include <QFrame>
#include <QHBoxLayout>
#include <QHash>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QUrl>
#include <QVBoxLayout>

namespace {

constexpr int kMountPointCallTimeoutMs = 120000;

QIcon firstThemeIcon(const QStringList &names) {
    for (const QString &name : names) {
        if (!name.isEmpty() && QIcon::hasThemeIcon(name))
            return QIcon::fromTheme(name);
    }
    return QIcon();
}

void clearLayout(QVBoxLayout *layout) {
    while (QLayoutItem *child = layout->takeAt(0)) {
        if (QWidget *w = child->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete child;
    }
}

void applyGroupPositions(const QList<QWidget *> &rows) {
    for (int i = 0; i < rows.size(); ++i) {
        const QString pos = rows.size() == 1 ? QStringLiteral("only")
                            : i == 0         ? QStringLiteral("first")
                            : i == rows.size() - 1 ? QStringLiteral("last")
                                                   : QStringLiteral("middle");
        rows.at(i)->setProperty("groupposition", pos);
        settingsrow::repolish(rows.at(i));
    }
}

QFrame *makeRowFrame(const QIcon &icon, const QString &title, const QString &description,
                     const QString &descTooltip, QWidget *controls, QWidget *parent,
                     bool muted = false) {
    auto *row = new QFrame(parent);
    row->setObjectName(QStringLiteral("settingsRow"));

    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    if (!icon.isNull()) {
        auto *iconLabel = new QLabel(row);
        iconLabel->setFixedSize(24, 24);
        iconLabel->setPixmap(icon.pixmap(24, 24, muted ? QIcon::Disabled : QIcon::Normal));
        layout->addWidget(iconLabel, 0, Qt::AlignVCenter);
    }

    auto *textCol = new QVBoxLayout;
    textCol->setContentsMargins(0, 0, 0, 0);
    textCol->setSpacing(2);

    auto *nameLabel = new QLabel(title, row);
    if (muted)
        nameLabel->setEnabled(false);
    textCol->addWidget(nameLabel);

    if (!description.isEmpty()) {
        auto *descLabel = new QLabel(description, row);
        descLabel->setObjectName(QStringLiteral("settingsRowDescription"));
        descLabel->setWordWrap(true);
        if (!descTooltip.isEmpty())
            descLabel->setToolTip(descTooltip);
        textCol->addWidget(descLabel);
    }

    layout->addLayout(textCol, 1);
    if (controls)
        layout->addWidget(controls, 0, Qt::AlignVCenter);
    return row;
}

QPushButton *makeIconButton(const QStringList &icons, const QString &tooltip, QWidget *parent) {
    auto *btn = new QPushButton(firstThemeIcon(icons), QString(), parent);
    btn->setToolTip(tooltip);
    return btn;
}

} // namespace

MountsPage::MountsPage() {
    m_page = new settings_page(QLatin1String(mounts::settings_path), tr("Mounts"),
                               QStringLiteral("drive-harddisk"), 20);
    m_page->set_keywords({
        QStringLiteral("mounts"), QStringLiteral("mountpoint"), QStringLiteral("fstab"),
        QStringLiteral("drives"), QStringLiteral("disks"), QStringLiteral("usb"),
        QStringLiteral("removable"), QStringLiteral("storage"), QStringLiteral("remount"),
        QStringLiteral("login"), QStringLiteral("automount"), QStringLiteral("network"),
        QStringLiteral("shares"), QStringLiteral("smb"), QStringLiteral("samba"),
        QStringLiteral("sftp"), QStringLiteral("ssh"), QStringLiteral("sshfs"),
        QStringLiteral("fuse"), QStringLiteral("webdav"), QStringLiteral("dav"),
        QStringLiteral("ftp"), QStringLiteral("nfs"), QStringLiteral("gvfs"),
        QStringLiteral("devices")
    });

    m_serviceBanner = new QLabel(tr("Mounts service is not running. Start the Forest shell to manage drives and network shares."));
    m_serviceBanner->setObjectName(QStringLiteral("displaysErrorLabel"));
    m_serviceBanner->setWordWrap(true);
    m_serviceBanner->hide();
    m_page->add_child(new settings_widget(QString(), QString(), m_serviceBanner, true));

    // Drives group
    m_drivesContainer = new QWidget;
    m_drivesLayout = new QVBoxLayout(m_drivesContainer);
    m_drivesLayout->setContentsMargins(0, 0, 0, 0);
    m_drivesLayout->setSpacing(0);
    auto *drivesGroup = new settings_widget_group(tr("Drives"));
    drivesGroup->add_child(new settings_widget(QString(), QString(), m_drivesContainer, true));
    m_page->add_child(drivesGroup);

    // Network Shares group
    m_sharesContainer = new QWidget;
    m_sharesLayout = new QVBoxLayout(m_sharesContainer);
    m_sharesLayout->setContentsMargins(0, 0, 0, 0);
    m_sharesLayout->setSpacing(0);
    auto *sharesGroup = new settings_widget_group(tr("Network Shares"));
    sharesGroup->add_child(new settings_widget(QString(), QString(), m_sharesContainer, true));
    m_page->add_child(sharesGroup);

    XdgActivation::instance();

    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(QLatin1String(mounts::dbus_service),
                QLatin1String(mounts::dbus_path),
                QLatin1String(mounts::dbus_interface),
                QStringLiteral("itemsChanged"),
                this, SLOT(refreshItems()));
    bus.connect(QLatin1String(mounts::dbus_service),
                QLatin1String(mounts::dbus_path),
                QLatin1String(mounts::dbus_interface),
                QStringLiteral("configChanged"),
                this, SLOT(refreshConfig()));

    auto *watcher = new QDBusServiceWatcher(
        QLatin1String(mounts::dbus_service), bus,
        QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, &MountsPage::refreshAll);

    connect(m_page, &settings_page::opened, this, &MountsPage::refreshAll);

    rebuildDrives();
    rebuildShares();
}

void MountsPage::refreshAll() {
    refreshItems();
    refreshConfig();
}

void MountsPage::refreshItems() {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(mounts::dbus_service),
        QLatin1String(mounts::dbus_path),
        QLatin1String(mounts::dbus_interface),
        QStringLiteral("listItems"));

    ++m_inFlightRefreshes;
    const quint64 seq = ++m_itemsSeq;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, seq](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        w->deleteLater();
        --m_inFlightRefreshes;
        if (seq == m_itemsSeq) {
            if (reply.isValid()) {
                m_serviceReachable = true;
                m_items = mounts::fromJson(reply.value());
            } else {
                m_serviceReachable = false;
                m_items.clear();
            }
        }
        finishRefresh();
    });
}

void MountsPage::refreshConfig() {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(mounts::dbus_service),
        QLatin1String(mounts::dbus_path),
        QLatin1String(mounts::dbus_interface),
        QStringLiteral("getConfig"));

    ++m_inFlightRefreshes;
    const quint64 seq = ++m_configSeq;
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, seq](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        w->deleteLater();
        --m_inFlightRefreshes;
        if (seq == m_configSeq) {
            if (reply.isValid()) {
                m_serviceReachable = true;
                m_config = mounts::MountsConfig::fromJson(reply.value());
            } else {
                m_serviceReachable = false;
                m_config = {};
            }
        }
        finishRefresh();
    });
}

void MountsPage::finishRefresh() {
    if (m_inFlightRefreshes > 0)
        return;
    updateServiceBanner();
    rebuildDrives();
    rebuildShares();
}

void MountsPage::updateServiceBanner() {
    m_serviceBanner->setVisible(!m_serviceReachable);
}

void MountsPage::rebuildDrives() {
    clearLayout(m_drivesLayout);
    QList<QWidget *> rows;
    QSet<QString> connectedUuids;
    QWidget *flashTarget = nullptr;

    for (const mounts::MountItem &item : std::as_const(m_items)) {
        if (item.isNetwork() || item.kind == QLatin1String("system"))
            continue;
        if (!item.uuid.isEmpty())
            connectedUuids.insert(item.uuid);

        const bool remounts = !item.uuid.isEmpty()
            && (item.mountAtLogin || m_config.hasRemountDrive(item.uuid));
        const bool supportsRemount = !item.uuid.isEmpty()
            && item.kind != QLatin1String("device")
            && item.kind != QLatin1String("optical");

        QStringList descParts;
        if (item.busy) {
            descParts << tr("Working…");
        } else if (item.mounted) {
            if (!item.subtitle.isEmpty())
                descParts << item.subtitle;
            if (!item.mountPath.isEmpty() && item.mountPath != item.subtitle)
                descParts << item.mountPath;
            if (!item.configuredMountPoint.isEmpty() && item.configuredMountPoint != item.mountPath)
                descParts << tr("Next mount: %1").arg(item.configuredMountPoint);
        } else {
            if (!item.subtitle.isEmpty())
                descParts << item.subtitle;
            if (!item.configuredMountPoint.isEmpty())
                descParts << item.configuredMountPoint;
        }
        if (remounts)
            descParts << tr("Mounts at login");

        auto *controls = new QWidget(m_drivesContainer);
        auto *ctlLayout = new QHBoxLayout(controls);
        ctlLayout->setContentsMargins(0, 0, 0, 0);
        ctlLayout->setSpacing(6);

        const QString id = item.id;
        if (item.mounted) {
            auto *openBtn = makeIconButton({QStringLiteral("folder-open")},
                                           tr("Open in file manager"), controls);
            openBtn->setEnabled(m_serviceReachable && !item.busy);
            connect(openBtn, &QPushButton::clicked, this, [this, id] { onOpenItem(id); });
            ctlLayout->addWidget(openBtn);
        } else if (item.canMount) {
            const bool locked = item.kind == QLatin1String("encrypted");
            const QStringList icons = locked
                ? QStringList{QStringLiteral("object-unlocked"), QStringLiteral("udiskie-unlock"),
                              QStringLiteral("unlock")}
                : QStringList{QStringLiteral("media-mount"), QStringLiteral("udiskie-mount"),
                              QStringLiteral("go-up"), QStringLiteral("drive-removable-media")};
            auto *mountBtn = makeIconButton(icons, locked ? tr("Unlock") : tr("Mount"), controls);
            mountBtn->setEnabled(m_serviceReachable && !item.busy);
            connect(mountBtn, &QPushButton::clicked, this, [this, id] {
                callMountAction(QStringLiteral("mount"), id);
            });
            ctlLayout->addWidget(mountBtn);
        }

        if (item.canEject) {
            auto *ejectBtn = makeIconButton(
                {QStringLiteral("media-eject"), QStringLiteral("udiskie-eject")},
                item.kind == QLatin1String("optical") ? tr("Eject") : tr("Safely remove"),
                controls);
            ejectBtn->setEnabled(m_serviceReachable && !item.busy);
            connect(ejectBtn, &QPushButton::clicked, this, [this, id] {
                callMountAction(QStringLiteral("eject"), id);
            });
            ctlLayout->addWidget(ejectBtn);
        } else if (item.mounted && item.canUnmount) {
            auto *unmountBtn = makeIconButton(
                {QStringLiteral("media-eject"), QStringLiteral("udiskie-unmount")},
                tr("Unmount"), controls);
            unmountBtn->setEnabled(m_serviceReachable && !item.busy);
            connect(unmountBtn, &QPushButton::clicked, this, [this, id] {
                callMountAction(QStringLiteral("unmount"), id);
            });
            ctlLayout->addWidget(unmountBtn);
        }

        if (supportsRemount || item.canEditMountPoint) {
            auto *editBtn = makeIconButton(
                {QStringLiteral("configure"), QStringLiteral("document-edit"), QStringLiteral("edit")},
                tr("Drive settings"), controls);
            editBtn->setEnabled(m_serviceReachable && !item.busy);
            connect(editBtn, &QPushButton::clicked, this, [this, item] { onConfigureDrive(item); });
            ctlLayout->addWidget(editBtn);
        }

        const QIcon devIcon = firstThemeIcon({
            item.icon, QStringLiteral("drive-removable-media"), QStringLiteral("drive-harddisk")
        });
        const QString tip = !item.uuid.isEmpty() ? tr("UUID: %1").arg(item.uuid) : QString();
        QFrame *row = makeRowFrame(devIcon, item.name, descParts.join(QStringLiteral(" · ")),
                                   tip, controls, m_drivesContainer);
        m_drivesLayout->addWidget(row);
        rows.append(row);

        if (!m_pendingFlashKey.isEmpty() && m_pendingFlashKey == QStringLiteral("drv:") + item.uuid)
            flashTarget = row;
    }

    for (const mounts::RemountDrive &drv : std::as_const(m_config.remountDrives)) {
        if (connectedUuids.contains(drv.uuid))
            continue;

        auto *controls = new QWidget(m_drivesContainer);
        auto *ctlLayout = new QHBoxLayout(controls);
        ctlLayout->setContentsMargins(0, 0, 0, 0);
        ctlLayout->setSpacing(6);

        auto *removeBtn = makeIconButton({QStringLiteral("edit-delete")},
                                         tr("Forget drive"), controls);
        removeBtn->setEnabled(m_serviceReachable);
        const QString uuid = drv.uuid;
        connect(removeBtn, &QPushButton::clicked, this, [this, uuid] {
            onSetDriveRemount(uuid, false, QString(), QString());
        });
        ctlLayout->addWidget(removeBtn);

        const QIcon devIcon = firstThemeIcon({
            drv.icon, QStringLiteral("drive-removable-media"), QStringLiteral("drive-harddisk")
        });
        const QString title = drv.name.isEmpty() ? drv.uuid : drv.name;
        QFrame *row = makeRowFrame(
            devIcon, title, tr("Not connected · Mounts at login"),
            tr("UUID: %1").arg(drv.uuid), controls, m_drivesContainer, true);
        m_drivesLayout->addWidget(row);
        rows.append(row);
    }

    if (rows.isEmpty()) {
        auto *emptyRow = new QFrame(m_drivesContainer);
        emptyRow->setObjectName(QStringLiteral("settingsRow"));
        auto *l = new QHBoxLayout(emptyRow);
        l->setContentsMargins(0, 0, 0, 0);
        auto *lbl = new QLabel(tr("No removable or mountable drives detected."), emptyRow);
        lbl->setObjectName(QStringLiteral("settingsNoteLabel"));
        l->addWidget(lbl);
        m_drivesLayout->addWidget(emptyRow);
        rows.append(emptyRow);
    }

    applyGroupPositions(rows);
    if (flashTarget) {
        settingsrow::flash(flashTarget, "saved",
                           m_pendingFlashError ? QStringLiteral("error") : QStringLiteral("true"),
                           m_pendingFlashError ? 3000 : 1000);
        m_pendingFlashKey.clear();
    }
}

void MountsPage::rebuildShares() {
    clearLayout(m_sharesLayout);
    QList<QWidget *> rows;
    QWidget *flashTarget = nullptr;

    QHash<QString, mounts::MountItem> liveById;
    for (const mounts::MountItem &it : std::as_const(m_items))
        liveById.insert(it.id, it);

    for (const mounts::SavedShare &share : std::as_const(m_config.shares)) {
        const QString itemId = QStringLiteral("gio:saved:") + share.id;
        const auto liveIt = liveById.constFind(itemId);
        const bool hasLive = (liveIt != liveById.constEnd());
        const bool mounted = hasLive && liveIt->mounted;
        const bool busy = hasLive && liveIt->busy;
        const bool canUnmount = hasLive && liveIt->canUnmount;

        const QString displayUri = mounts::sanitizeUri(share.uri);
        QStringList descParts;
        if (busy)
            descParts << tr("Working…");
        else if (mounted)
            descParts << tr("Connected");
        else
            descParts << tr("Not connected");
        descParts << displayUri;
        if (share.mountAtLogin)
            descParts << tr("Connects at login");

        auto *controls = new QWidget(m_sharesContainer);
        auto *ctlLayout = new QHBoxLayout(controls);
        ctlLayout->setContentsMargins(0, 0, 0, 0);
        ctlLayout->setSpacing(6);

        if (mounted) {
            auto *openBtn = makeIconButton({QStringLiteral("folder-open")},
                                           tr("Open in file manager"), controls);
            openBtn->setEnabled(m_serviceReachable && !busy);
            connect(openBtn, &QPushButton::clicked, this, [this, itemId] { onOpenItem(itemId); });
            ctlLayout->addWidget(openBtn);

            auto *discBtn = makeIconButton(
                {QStringLiteral("media-eject"), QStringLiteral("udiskie-unmount")},
                tr("Disconnect"), controls);
            discBtn->setEnabled(m_serviceReachable && !busy && canUnmount);
            connect(discBtn, &QPushButton::clicked, this, [this, itemId] {
                callMountAction(QStringLiteral("unmount"), itemId);
            });
            ctlLayout->addWidget(discBtn);
        } else {
            auto *connBtn = makeIconButton(
                {QStringLiteral("network-connect"), QStringLiteral("media-mount"), QStringLiteral("go-up")},
                tr("Connect"), controls);
            connBtn->setEnabled(m_serviceReachable && !busy);
            connect(connBtn, &QPushButton::clicked, this, [this, itemId] {
                callMountAction(QStringLiteral("mount"), itemId);
            });
            ctlLayout->addWidget(connBtn);
        }

        auto *editBtn = makeIconButton(
            {QStringLiteral("configure"), QStringLiteral("document-edit"), QStringLiteral("edit")},
            tr("Share settings"), controls);
        editBtn->setEnabled(m_serviceReachable);
        connect(editBtn, &QPushButton::clicked, this, [this, share] { onEditShare(share); });
        ctlLayout->addWidget(editBtn);

        auto *removeBtn = makeIconButton({QStringLiteral("edit-delete")}, tr("Remove"), controls);
        removeBtn->setEnabled(m_serviceReachable);
        connect(removeBtn, &QPushButton::clicked, this, [this, share] { onRemoveShare(share); });
        ctlLayout->addWidget(removeBtn);

        const QIcon shareIcon = firstThemeIcon({
            hasLive ? liveIt->icon : QString(), QStringLiteral("folder-remote")
        });
        QFrame *row = makeRowFrame(shareIcon, share.name, descParts.join(QStringLiteral(" · ")),
                                   displayUri, controls, m_sharesContainer);
        m_sharesLayout->addWidget(row);
        rows.append(row);

        if (!m_pendingFlashKey.isEmpty() && m_pendingFlashKey == QStringLiteral("share:") + share.id)
            flashTarget = row;
    }

    for (const mounts::SavedSshfs &entry : std::as_const(m_config.sshfsMounts)) {
        const QString itemId = QStringLiteral("sshfs:saved:") + entry.id;
        const auto liveIt = liveById.constFind(itemId);
        const bool hasLive = (liveIt != liveById.constEnd());
        const bool mounted = hasLive && liveIt->mounted;
        const bool busy = hasLive && liveIt->busy;
        const bool canUnmount = hasLive && liveIt->canUnmount;

        QString remote = mounts::formatSshfsRemote(entry.user, entry.host, entry.remotePath);
        if (entry.port > 0)
            remote += tr(" (port %1)").arg(entry.port);
        const QString shortMp = mounts::shortenHomePath(entry.mountPoint);

        QStringList descParts;
        if (busy)
            descParts << tr("Working…");
        else if (mounted)
            descParts << tr("Connected");
        else
            descParts << tr("Not connected");
        descParts << tr("SSHFS");
        descParts << QStringLiteral("%1 → %2").arg(remote, shortMp);
        if (entry.mountAtLogin)
            descParts << tr("Mounts at login");

        auto *controls = new QWidget(m_sharesContainer);
        auto *ctlLayout = new QHBoxLayout(controls);
        ctlLayout->setContentsMargins(0, 0, 0, 0);
        ctlLayout->setSpacing(6);

        if (mounted) {
            auto *openBtn = makeIconButton({QStringLiteral("folder-open")},
                                           tr("Open in file manager"), controls);
            openBtn->setEnabled(m_serviceReachable && !busy);
            connect(openBtn, &QPushButton::clicked, this, [this, itemId] { onOpenItem(itemId); });
            ctlLayout->addWidget(openBtn);

            auto *discBtn = makeIconButton(
                {QStringLiteral("media-eject"), QStringLiteral("udiskie-unmount")},
                tr("Disconnect"), controls);
            discBtn->setEnabled(m_serviceReachable && !busy && canUnmount);
            connect(discBtn, &QPushButton::clicked, this, [this, itemId] {
                callMountAction(QStringLiteral("unmount"), itemId);
            });
            ctlLayout->addWidget(discBtn);
        } else {
            auto *connBtn = makeIconButton(
                {QStringLiteral("network-connect"), QStringLiteral("media-mount"), QStringLiteral("go-up")},
                tr("Connect"), controls);
            connBtn->setEnabled(m_serviceReachable && !busy);
            connect(connBtn, &QPushButton::clicked, this, [this, itemId] {
                callMountAction(QStringLiteral("mount"), itemId);
            });
            ctlLayout->addWidget(connBtn);
        }

        auto *editBtn = makeIconButton(
            {QStringLiteral("configure"), QStringLiteral("document-edit"), QStringLiteral("edit")},
            tr("Mount settings"), controls);
        editBtn->setEnabled(m_serviceReachable);
        connect(editBtn, &QPushButton::clicked, this, [this, entry] { onEditSshfs(entry); });
        ctlLayout->addWidget(editBtn);

        auto *removeBtn = makeIconButton({QStringLiteral("edit-delete")}, tr("Remove"), controls);
        removeBtn->setEnabled(m_serviceReachable);
        connect(removeBtn, &QPushButton::clicked, this, [this, entry] { onRemoveSshfs(entry); });
        ctlLayout->addWidget(removeBtn);

        const QIcon shareIcon = firstThemeIcon({
            hasLive ? liveIt->icon : QString(), QStringLiteral("folder-remote")
        });
        const QString tip = QStringLiteral("%1 → %2").arg(remote, entry.mountPoint);
        QFrame *row = makeRowFrame(shareIcon, entry.name, descParts.join(QStringLiteral(" · ")),
                                   tip, controls, m_sharesContainer);
        m_sharesLayout->addWidget(row);
        rows.append(row);

        if (!m_pendingFlashKey.isEmpty() && m_pendingFlashKey == QStringLiteral("sshfs:") + entry.id)
            flashTarget = row;
    }

    // Surface active unsaved GVfs and SSHFS network mounts so the user can save or disconnect them.
    for (const mounts::MountItem &item : std::as_const(m_items)) {
        if (!item.isNetwork() || item.saved)
            continue;

        const bool isSshfs = (item.kind == QLatin1String("sshfs"));
        const QString displayTarget = isSshfs
            ? QStringLiteral("%1 → %2").arg(item.uri, mounts::shortenHomePath(item.mountPath))
            : mounts::sanitizeUri(item.uri);
        const QString tooltip = isSshfs
            ? QStringLiteral("%1 → %2").arg(item.uri, item.mountPath)
            : displayTarget;
        const QString desc = isSshfs
            ? (item.busy ? tr("Working… · SSHFS · %1").arg(displayTarget)
                         : tr("Connected (not saved) · SSHFS · %1").arg(displayTarget))
            : (item.busy ? tr("Working… · %1").arg(displayTarget)
                         : tr("Connected (not saved) · %1").arg(displayTarget));

        auto *controls = new QWidget(m_sharesContainer);
        auto *ctlLayout = new QHBoxLayout(controls);
        ctlLayout->setContentsMargins(0, 0, 0, 0);
        ctlLayout->setSpacing(6);

        if (isSshfs) {
            mounts::SavedSshfs prefill;
            prefill.name = item.name;
            prefill.mountPoint = item.mountPath;
            if (mounts::parseSshfsRemote(item.uri, &prefill.user, &prefill.host, &prefill.remotePath)) {
                auto *saveBtn = new QPushButton(tr("Save"), controls);
                saveBtn->setToolTip(tr("Save this SSHFS mount to reconnect later"));
                saveBtn->setEnabled(m_serviceReachable);
                connect(saveBtn, &QPushButton::clicked, this, [this, prefill] { onAddSshfs(prefill); });
                ctlLayout->addWidget(saveBtn);
            }
        } else if (mounts::isSupportedShareScheme(QUrl(item.uri).scheme())) {
            auto *saveBtn = new QPushButton(tr("Save"), controls);
            saveBtn->setToolTip(tr("Save this share to reconnect later"));
            saveBtn->setEnabled(m_serviceReachable);
            mounts::SavedShare prefill;
            prefill.name = item.name;
            prefill.uri = item.uri;
            connect(saveBtn, &QPushButton::clicked, this, [this, prefill] { onAddShare(prefill); });
            ctlLayout->addWidget(saveBtn);
        }

        const QString id = item.id;
        auto *openBtn = makeIconButton({QStringLiteral("folder-open")},
                                       tr("Open in file manager"), controls);
        openBtn->setEnabled(m_serviceReachable && !item.busy);
        connect(openBtn, &QPushButton::clicked, this, [this, id] { onOpenItem(id); });
        ctlLayout->addWidget(openBtn);

        auto *discBtn = makeIconButton(
            {QStringLiteral("media-eject"), QStringLiteral("udiskie-unmount")},
            tr("Disconnect"), controls);
        discBtn->setEnabled(m_serviceReachable && !item.busy && item.canUnmount);
        connect(discBtn, &QPushButton::clicked, this, [this, id] {
            callMountAction(QStringLiteral("unmount"), id);
        });
        ctlLayout->addWidget(discBtn);

        const QIcon shareIcon = firstThemeIcon({item.icon, QStringLiteral("folder-remote")});
        QFrame *row = makeRowFrame(shareIcon, item.name, desc, tooltip, controls, m_sharesContainer);
        m_sharesLayout->addWidget(row);
        rows.append(row);
    }

    // Final "Add network share" row.
    auto *addBtn = new QPushButton(
        firstThemeIcon({QStringLiteral("list-add"), QStringLiteral("edit-add")}),
        tr("Add"), m_sharesContainer);
    addBtn->setEnabled(m_serviceReachable);
    connect(addBtn, &QPushButton::clicked, this, [this] { onAddShare(); });

    QFrame *addRow = makeRowFrame(
        QIcon(), tr("Add network share"), tr("SMB, SFTP, SSHFS, WebDAV, FTP, or NFS"),
        QString(), addBtn, m_sharesContainer);
    m_sharesLayout->addWidget(addRow);
    rows.append(addRow);

    applyGroupPositions(rows);
    if (flashTarget) {
        settingsrow::flash(flashTarget, "saved",
                           m_pendingFlashError ? QStringLiteral("error") : QStringLiteral("true"),
                           m_pendingFlashError ? 3000 : 1000);
        m_pendingFlashKey.clear();
    }
}

void MountsPage::onConfigureDrive(const mounts::MountItem &item) {
    const bool remounts = !item.uuid.isEmpty()
        && (item.mountAtLogin || m_config.hasRemountDrive(item.uuid));
    const bool supportsRemount = !item.uuid.isEmpty()
        && item.kind != QLatin1String("device")
        && item.kind != QLatin1String("optical");

    QWidget *parentWin = m_drivesContainer ? m_drivesContainer->window() : nullptr;
    DriveDialog dlg(item, remounts, supportsRemount, parentWin);
    if (dlg.exec() != QDialog::Accepted)
        return;

    if (dlg.remountChanged())
        onSetDriveRemount(item.uuid, dlg.mountAtLogin(), item.name, item.icon);
    if (dlg.mountPointChanged())
        onSetDriveMountPoint(item.id, item.uuid, dlg.customMountPoint());
}

void MountsPage::onSetDriveRemount(const QString &uuid, bool enabled,
                                   const QString &name, const QString &icon) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(mounts::dbus_service),
        QLatin1String(mounts::dbus_path),
        QLatin1String(mounts::dbus_interface),
        QStringLiteral("setDriveRemount"));
    msg << uuid << enabled << name << icon;

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, uuid](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<bool> reply = *w;
        w->deleteLater();
        const bool ok = reply.isValid() && reply.value();
        m_pendingFlashKey = QStringLiteral("drv:") + uuid;
        m_pendingFlashError = !ok;
        refreshAll();
    });
}

void MountsPage::onSetDriveMountPoint(const QString &id, const QString &uuid, const QString &mountPoint) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(mounts::dbus_service),
        QLatin1String(mounts::dbus_path),
        QLatin1String(mounts::dbus_interface),
        QStringLiteral("setDriveMountPoint"));
    msg << id << mountPoint;

    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(msg, kMountPointCallTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, uuid](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        w->deleteLater();

        if (!reply.isValid()) {
            m_pendingFlashKey = QStringLiteral("drv:") + uuid;
            m_pendingFlashError = true;
            QMessageBox::warning(
                m_drivesContainer ? m_drivesContainer->window() : nullptr,
                tr("Could Not Update Mount Point"),
                reply.error().message());
            refreshAll();
            return;
        }

        const QString err = reply.value();
        if (err == QLatin1String("CANCELLED"))
            return;

        m_pendingFlashKey = QStringLiteral("drv:") + uuid;
        m_pendingFlashError = !err.isEmpty();
        if (!err.isEmpty()) {
            QMessageBox::warning(
                m_drivesContainer ? m_drivesContainer->window() : nullptr,
                tr("Could Not Update Mount Point"),
                err);
        }
        refreshAll();
    });
}

QStringList MountsPage::usedSshfsMountPoints(const QString &excludeId) const {
    QStringList out;
    out.reserve(m_config.sshfsMounts.size());
    for (const mounts::SavedSshfs &entry : std::as_const(m_config.sshfsMounts)) {
        if (entry.id != excludeId)
            out.append(QDir::cleanPath(entry.mountPoint));
    }
    return out;
}

void MountsPage::onAddShare(const mounts::SavedShare &initial) {
    QWidget *parentWin = m_sharesContainer ? m_sharesContainer->window() : nullptr;
    ShareDialog dlg(initial, false, usedSshfsMountPoints(), parentWin);
    if (dlg.exec() != QDialog::Accepted)
        return;
    if (dlg.isSshfs())
        onSaveSshfs(QString(), dlg.sshfsEntry());
    else
        onSaveShare(QString(), dlg.shareName(), dlg.shareUri(), dlg.mountAtLogin());
}

void MountsPage::onAddSshfs(const mounts::SavedSshfs &initial) {
    QWidget *parentWin = m_sharesContainer ? m_sharesContainer->window() : nullptr;
    ShareDialog dlg(initial, false, usedSshfsMountPoints(), parentWin);
    if (dlg.exec() != QDialog::Accepted)
        return;
    if (dlg.isSshfs())
        onSaveSshfs(QString(), dlg.sshfsEntry());
    else
        onSaveShare(QString(), dlg.shareName(), dlg.shareUri(), dlg.mountAtLogin());
}

void MountsPage::onEditShare(const mounts::SavedShare &share) {
    QWidget *parentWin = m_sharesContainer ? m_sharesContainer->window() : nullptr;
    ShareDialog dlg(share, true, usedSshfsMountPoints(), parentWin);
    if (dlg.exec() != QDialog::Accepted)
        return;
    if (dlg.isSshfs())
        onSaveSshfs(QString(), dlg.sshfsEntry(), share.id);
    else
        onSaveShare(share.id, dlg.shareName(), dlg.shareUri(), dlg.mountAtLogin());
}

void MountsPage::onEditSshfs(const mounts::SavedSshfs &entry) {
    QWidget *parentWin = m_sharesContainer ? m_sharesContainer->window() : nullptr;
    ShareDialog dlg(entry, true, usedSshfsMountPoints(entry.id), parentWin);
    if (dlg.exec() != QDialog::Accepted)
        return;
    if (dlg.isSshfs())
        onSaveSshfs(entry.id, dlg.sshfsEntry());
    else
        onSaveShare(QString(), dlg.shareName(), dlg.shareUri(), dlg.mountAtLogin(), entry.id);
}

void MountsPage::onSaveShare(const QString &id, const QString &name,
                             const QString &uri, bool mountAtLogin,
                             const QString &removeSshfsId) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(mounts::dbus_service),
        QLatin1String(mounts::dbus_path),
        QLatin1String(mounts::dbus_interface),
        QStringLiteral("saveShare"));
    msg << id << name << uri << mountAtLogin;

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, id, removeSshfsId](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        w->deleteLater();
        const QString savedId = reply.isValid() ? reply.value() : QString();
        if (savedId.isEmpty() && id.isEmpty()) {
            QMessageBox::warning(
                m_sharesContainer ? m_sharesContainer->window() : nullptr,
                tr("Could Not Save Network Share"),
                reply.isValid() ? tr("The share could not be saved.") : reply.error().message());
            refreshAll();
            return;
        }
        m_pendingFlashKey = QStringLiteral("share:") + (savedId.isEmpty() ? id : savedId);
        m_pendingFlashError = savedId.isEmpty();
        if (!savedId.isEmpty() && !removeSshfsId.isEmpty())
            removeEntrySilently(QStringLiteral("removeSshfsMount"), removeSshfsId);
        else
            refreshAll();
    });
}

void MountsPage::onSaveSshfs(const QString &id, const mounts::SavedSshfs &entry,
                             const QString &removeShareId) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(mounts::dbus_service),
        QLatin1String(mounts::dbus_path),
        QLatin1String(mounts::dbus_interface),
        QStringLiteral("saveSshfsMount"));
    msg << id << entry.name << entry.host << entry.port << entry.user
        << entry.remotePath << entry.mountPoint << entry.mountAtLogin;

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, id, removeShareId](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QString> reply = *w;
        w->deleteLater();
        const QString savedId = reply.isValid() ? reply.value() : QString();
        if (savedId.isEmpty() && id.isEmpty()) {
            QMessageBox::warning(
                m_sharesContainer ? m_sharesContainer->window() : nullptr,
                tr("Could Not Save SSHFS Mount"),
                reply.isValid() ? tr("The SSHFS mount could not be saved.") : reply.error().message());
            refreshAll();
            return;
        }
        m_pendingFlashKey = QStringLiteral("sshfs:") + (savedId.isEmpty() ? id : savedId);
        m_pendingFlashError = savedId.isEmpty();
        if (!savedId.isEmpty() && !removeShareId.isEmpty())
            removeEntrySilently(QStringLiteral("removeShare"), removeShareId);
        else
            refreshAll();
    });
}

void MountsPage::onRemoveShare(const mounts::SavedShare &share) {
    QWidget *parentWin = m_sharesContainer ? m_sharesContainer->window() : nullptr;
    const auto choice = QMessageBox::question(
        parentWin,
        tr("Remove Network Share"),
        tr("Remove saved share \"%1\"?").arg(share.name),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (choice != QMessageBox::Yes)
        return;

    removeEntrySilently(QStringLiteral("removeShare"), share.id);
}

void MountsPage::onRemoveSshfs(const mounts::SavedSshfs &entry) {
    QWidget *parentWin = m_sharesContainer ? m_sharesContainer->window() : nullptr;
    const auto choice = QMessageBox::question(
        parentWin,
        tr("Remove SSHFS Mount"),
        tr("Remove saved SSHFS mount \"%1\"?").arg(entry.name),
        QMessageBox::Yes | QMessageBox::Cancel,
        QMessageBox::Cancel);
    if (choice != QMessageBox::Yes)
        return;

    removeEntrySilently(QStringLiteral("removeSshfsMount"), entry.id);
}

void MountsPage::removeEntrySilently(const QString &method, const QString &id) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(mounts::dbus_service),
        QLatin1String(mounts::dbus_path),
        QLatin1String(mounts::dbus_interface),
        method);
    msg << id;

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        refreshAll();
    });
}

void MountsPage::onOpenItem(const QString &id) {
    QWidget *source = m_drivesContainer ? m_drivesContainer->window() : nullptr;
    XdgActivation::instance()->requestToken(source, [id](const QString &token) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QLatin1String(mounts::dbus_service),
            QLatin1String(mounts::dbus_path),
            QLatin1String(mounts::dbus_interface),
            QStringLiteral("open"));
        msg << id << token;
        QDBusConnection::sessionBus().asyncCall(msg);
    });
}

void MountsPage::callMountAction(const QString &method, const QString &id) {
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(mounts::dbus_service),
        QLatin1String(mounts::dbus_path),
        QLatin1String(mounts::dbus_interface),
        method);
    msg << id;
    QDBusConnection::sessionBus().asyncCall(msg);
}
