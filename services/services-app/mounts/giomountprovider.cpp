// SPDX-License-Identifier: LGPL-3.0-or-later

#include "giomountprovider.h"
#include "mountauthdialog.h"
#include "sshfsmountprovider.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QIcon>
#include <QLocale>
#include <QPointer>
#include <QSet>
#include <QStorageInfo>
#include <QTimer>
#include <QUrl>

// GLib's gdbusintrospection.h names a struct member `signals`.
#ifdef signals
#undef signals
#endif
#include <gio/gio.h>

struct UDisksConfigItem {
    QString type;
    QVariantMap details;
};
Q_DECLARE_METATYPE(UDisksConfigItem)
Q_DECLARE_METATYPE(QList<UDisksConfigItem>)

static QDBusArgument &operator<<(QDBusArgument &arg, const UDisksConfigItem &item) {
    arg.beginStructure();
    arg << item.type << item.details;
    arg.endStructure();
    return arg;
}

static const QDBusArgument &operator>>(const QDBusArgument &arg, UDisksConfigItem &item) {
    arg.beginStructure();
    arg >> item.type >> item.details;
    arg.endStructure();
    return arg;
}

namespace {

constexpr const char *kUdisksService = "org.freedesktop.UDisks2";
constexpr const char *kUdisksBlockIface = "org.freedesktop.UDisks2.Block";
constexpr int kUdisksConfigureTimeoutMs = 120000;

void registerUdisksMetaTypes() {
    static const bool registered = [] {
        qDBusRegisterMetaType<UDisksConfigItem>();
        qDBusRegisterMetaType<QList<UDisksConfigItem>>();
        return true;
    }();
    Q_UNUSED(registered);
}

QByteArray toCstrBytes(const QString &str) {
    QByteArray ba = str.toUtf8();
    ba.append('\0');
    return ba;
}

QString cstrToQString(const QByteArray &ba) {
    qsizetype len = ba.size();
    while (len > 0 && ba.at(len - 1) == '\0')
        --len;
    return QString::fromUtf8(ba.constData(), len);
}

QString udisksBlockPathForDevice(const QString &unixDev) {
    if (unixDev.isEmpty())
        return QString();
    const QString canonical = QFileInfo(unixDev).canonicalFilePath();
    const QString path = canonical.isEmpty() ? unixDev : canonical;
    if (!path.startsWith(QLatin1String("/dev/")))
        return QString();
    const QString leaf = path.mid(5);
    if (leaf.isEmpty() || leaf.contains(QLatin1Char('/')))
        return QString();
    return QStringLiteral("/org/freedesktop/UDisks2/block_devices/") + leaf;
}

bool readUdisksFstab(const QString &blockPath, UDisksConfigItem *outItem, int *outCount) {
    if (outCount)
        *outCount = 0;
    if (blockPath.isEmpty())
        return false;

    QDBusMessage call = QDBusMessage::createMethodCall(
        QLatin1String(kUdisksService),
        blockPath,
        QStringLiteral("org.freedesktop.DBus.Properties"),
        QStringLiteral("Get"));
    call << QLatin1String(kUdisksBlockIface) << QStringLiteral("Configuration");

    const QDBusMessage reply = QDBusConnection::systemBus().call(call, QDBus::Block, 500);
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
        return false;

    const QDBusVariant dbusVar = reply.arguments().first().value<QDBusVariant>();
    const QDBusArgument arg = dbusVar.variant().value<QDBusArgument>();
    QList<UDisksConfigItem> items;
    arg >> items;

    int count = 0;
    for (const UDisksConfigItem &it : std::as_const(items)) {
        if (it.type == QLatin1String("fstab")) {
            if (count == 0 && outItem)
                *outItem = it;
            ++count;
        }
    }
    if (outCount)
        *outCount = count;
    return true;
}

struct AuthOpState {
    QPointer<MountAuthDialog> dialog;
    bool replied = false;
};

void destroyAuthState(gpointer data) {
    auto *state = static_cast<AuthOpState *>(data);
    state->replied = true;
    if (state->dialog)
        state->dialog->close();
    delete state;
}

void onAskPassword(GMountOperation *op, const gchar *message, const gchar *defaultUser,
                   const gchar *defaultDomain, GAskPasswordFlags flags, gpointer userData) {
    auto *state = static_cast<AuthOpState *>(userData);
    if (state->dialog) {
        state->replied = true;
        state->dialog->close();
    }
    state->replied = false;

    MountAuthDialog::PasswordOptions opts;
    opts.message = QString::fromUtf8(message ? message : "");
    opts.defaultUser = QString::fromUtf8(defaultUser ? defaultUser : "");
    opts.defaultDomain = QString::fromUtf8(defaultDomain ? defaultDomain : "");
    opts.needPassword = (flags & G_ASK_PASSWORD_NEED_PASSWORD) != 0;
    opts.needUsername = (flags & G_ASK_PASSWORD_NEED_USERNAME) != 0;
    opts.needDomain = (flags & G_ASK_PASSWORD_NEED_DOMAIN) != 0;
    opts.allowAnonymous = (flags & G_ASK_PASSWORD_ANONYMOUS_SUPPORTED) != 0;
    opts.canSave = (flags & G_ASK_PASSWORD_SAVING_SUPPORTED) != 0;

    MountAuthDialog *dlg = MountAuthDialog::forPassword(opts);
    state->dialog = dlg;

    g_object_ref(op);
    QObject::connect(dlg, &QDialog::finished, dlg, [op, state, dlg](int result) {
        if (!state->replied) {
            state->replied = true;
            if (result == QDialog::Accepted) {
                if (dlg->anonymous()) {
                    g_mount_operation_set_anonymous(op, TRUE);
                } else {
                    if (!dlg->username().isEmpty())
                        g_mount_operation_set_username(op, dlg->username().toUtf8().constData());
                    if (!dlg->domain().isEmpty())
                        g_mount_operation_set_domain(op, dlg->domain().toUtf8().constData());
                    g_mount_operation_set_password(op, dlg->password().toUtf8().constData());
                    g_mount_operation_set_password_save(
                        op, dlg->rememberPassword() ? G_PASSWORD_SAVE_PERMANENTLY : G_PASSWORD_SAVE_NEVER);
                }
                g_mount_operation_reply(op, G_MOUNT_OPERATION_HANDLED);
            } else {
                g_mount_operation_reply(op, G_MOUNT_OPERATION_ABORTED);
            }
        }
        g_object_unref(op);
    });

    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void onAskQuestion(GMountOperation *op, const gchar *message, const GStrv choices, gpointer userData) {
    auto *state = static_cast<AuthOpState *>(userData);
    if (state->dialog) {
        state->replied = true;
        state->dialog->close();
    }
    state->replied = false;

    QStringList choiceList;
    if (choices) {
        for (int i = 0; choices[i]; ++i)
            choiceList.append(QString::fromUtf8(choices[i]));
    }

    MountAuthDialog *dlg = MountAuthDialog::forQuestion(
        QString(), QString::fromUtf8(message ? message : ""), choiceList);
    state->dialog = dlg;

    g_object_ref(op);
    QObject::connect(dlg, &QDialog::finished, dlg, [op, state, dlg](int result) {
        if (!state->replied) {
            state->replied = true;
            if (result == QDialog::Accepted) {
                g_mount_operation_set_choice(op, dlg->selectedChoice());
                g_mount_operation_reply(op, G_MOUNT_OPERATION_HANDLED);
            } else {
                g_mount_operation_reply(op, G_MOUNT_OPERATION_ABORTED);
            }
        }
        g_object_unref(op);
    });

    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void onMountOpAborted(GMountOperation *, gpointer userData) {
    auto *state = static_cast<AuthOpState *>(userData);
    state->replied = true;
    if (state->dialog)
        state->dialog->close();
}

GMountOperation *createMountOperation() {
    GMountOperation *op = g_mount_operation_new();
    auto *state = new AuthOpState;
    g_object_set_data_full(G_OBJECT(op), "forest-auth", state, destroyAuthState);
    g_signal_connect(op, "ask-password", G_CALLBACK(onAskPassword), state);
    g_signal_connect(op, "ask-question", G_CALLBACK(onAskQuestion), state);
    g_signal_connect(op, "aborted", G_CALLBACK(onMountOpAborted), state);
    return op;
}

QString takeGString(gchar *str) {
    if (!str)
        return QString();
    QString out = QString::fromUtf8(str);
    g_free(str);
    return out;
}

QString iconNameFromGIcon(GIcon *icon, const QString &fallback) {
    if (!icon)
        return fallback;
    if (G_IS_EMBLEMED_ICON(icon))
        icon = g_emblemed_icon_get_icon(G_EMBLEMED_ICON(icon));

    if (G_IS_THEMED_ICON(icon)) {
        const gchar *const *names = g_themed_icon_get_names(G_THEMED_ICON(icon));
        QString first;
        if (names) {
            for (int i = 0; names[i]; ++i) {
                const QString name = QString::fromUtf8(names[i]);
                if (first.isEmpty())
                    first = name;
                if (QIcon::hasThemeIcon(name))
                    return name;
            }
        }
        if (!first.isEmpty())
            return first;
    }
    return fallback;
}

bool isIgnoredVirtualScheme(const QString &scheme) {
    static const QSet<QString> ignored = {
        QStringLiteral("trash"),     QStringLiteral("recent"),   QStringLiteral("computer"),
        QStringLiteral("network"),   QStringLiteral("burn"),     QStringLiteral("admin"),
        QStringLiteral("dns-sd"),    QStringLiteral("localtest"), QStringLiteral("google-drive")
    };
    return ignored.contains(scheme);
}

bool isNetworkScheme(const QString &scheme) {
    static const QSet<QString> net = {
        QStringLiteral("smb"),  QStringLiteral("sftp"), QStringLiteral("ssh"),
        QStringLiteral("dav"),  QStringLiteral("davs"), QStringLiteral("ftp"),
        QStringLiteral("ftps"), QStringLiteral("ftpis"), QStringLiteral("nfs"),
        QStringLiteral("afp")
    };
    return net.contains(scheme);
}

bool isDeviceScheme(const QString &scheme) {
    static const QSet<QString> dev = {
        QStringLiteral("mtp"), QStringLiteral("gphoto2"), QStringLiteral("afc"),
        QStringLiteral("cdda")
    };
    return dev.contains(scheme);
}

QString fallbackIconForKind(const QString &kind) {
    if (kind == QLatin1String("optical"))
        return QStringLiteral("media-optical");
    if (kind == QLatin1String("encrypted"))
        return QStringLiteral("drive-removable-media");
    if (kind == QLatin1String("device"))
        return QStringLiteral("phone");
    if (kind == QLatin1String("network"))
        return QStringLiteral("folder-remote");
    return QStringLiteral("drive-removable-media");
}

QString formatCapacitySubtitle(qint64 freeBytes, qint64 totalBytes) {
    const QLocale loc;
    return QObject::tr("%1 free of %2")
        .arg(loc.formattedDataSize(freeBytes, 1), loc.formattedDataSize(totalBytes, 1));
}

bool isCancelledError(GError *err) {
    return err && (g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED)
                   || g_error_matches(err, G_IO_ERROR, G_IO_ERROR_FAILED_HANDLED));
}

} // namespace

struct GioMountProvider::Impl {
    struct Entry {
        GVolume *vol = nullptr;
        GMount *mnt = nullptr;
        GDrive *drv = nullptr;
        QString savedUri;
        QString blockObjectPath;
        mounts::MountItem item;

        Entry() = default;
        ~Entry() { clear(); }
        Entry(const Entry &o)
            : vol(o.vol ? G_VOLUME(g_object_ref(o.vol)) : nullptr),
              mnt(o.mnt ? G_MOUNT(g_object_ref(o.mnt)) : nullptr),
              drv(o.drv ? G_DRIVE(g_object_ref(o.drv)) : nullptr),
              savedUri(o.savedUri),
              blockObjectPath(o.blockObjectPath),
              item(o.item) {}
        Entry &operator=(const Entry &o) {
            if (this != &o) {
                Entry copy(o);
                *this = std::move(copy);
            }
            return *this;
        }
        Entry(Entry &&o) noexcept
            : vol(o.vol), mnt(o.mnt), drv(o.drv), savedUri(std::move(o.savedUri)),
              blockObjectPath(std::move(o.blockObjectPath)), item(std::move(o.item)) {
            o.vol = nullptr;
            o.mnt = nullptr;
            o.drv = nullptr;
        }
        Entry &operator=(Entry &&o) noexcept {
            if (this != &o) {
                clear();
                vol = o.vol; mnt = o.mnt; drv = o.drv;
                savedUri = std::move(o.savedUri);
                blockObjectPath = std::move(o.blockObjectPath);
                item = std::move(o.item);
                o.vol = nullptr; o.mnt = nullptr; o.drv = nullptr;
            }
            return *this;
        }

        void clear() {
            if (vol) { g_object_unref(vol); vol = nullptr; }
            if (mnt) { g_object_unref(mnt); mnt = nullptr; }
            if (drv) { g_object_unref(drv); drv = nullptr; }
        }
    };

    struct OpContext {
        QPointer<GioMountProvider> provider;
        QString id;
        QString op;
        GCancellable *cancellable = nullptr;
        GMountOperation *mountOp = nullptr;

        ~OpContext() {
            if (cancellable)
                g_object_unref(cancellable);
            if (mountOp)
                g_object_unref(mountOp);
        }
    };

    GVolumeMonitor *monitor = nullptr;
    QList<gulong> signalIds;
    QHash<QString, Entry> entries;
    QStringList order;
    QSet<GCancellable *> activeCancellables;
    // Bridges the brief gap between g_file_mount_enclosing_volume_finish and GVolumeMonitor's mount-added.
    QHash<QString, GMount *> justMounted;

    void clearJustMounted() {
        for (GMount *m : std::as_const(justMounted))
            g_object_unref(m);
        justMounted.clear();
    }

    void dropJustMounted(const QString &id) {
        if (GMount *m = justMounted.take(id))
            g_object_unref(m);
    }

    void setJustMounted(GioMountProvider *provider, const QString &id, GMount *mnt) {
        dropJustMounted(id);
        if (!mnt)
            return;
        justMounted.insert(id, mnt);
        QPointer<GioMountProvider> guard(provider);
        QTimer::singleShot(1500, provider, [guard, id] {
            if (guard)
                guard->d->dropJustMounted(id);
        });
    }

    static void onMonitorEvent(GVolumeMonitor *, gpointer, gpointer userData) {
        static_cast<GioMountProvider *>(userData)->scheduleRefresh();
    }

    OpContext *startOp(GioMountProvider *provider, const QString &id, const QString &op, bool needMountOp) {
        auto *ctx = new OpContext;
        ctx->provider = provider;
        ctx->id = id;
        ctx->op = op;
        ctx->cancellable = g_cancellable_new();
        activeCancellables.insert(ctx->cancellable);
        if (needMountOp)
            ctx->mountOp = createMountOperation();
        provider->setBusy(id, true);
        return ctx;
    }

    static void completeOp(OpContext *ctx, gboolean ok, GError *err) {
        QString errMsg;
        if (!ok && err && !isCancelledError(err))
            errMsg = QString::fromUtf8(err->message);
        if (err)
            g_error_free(err);

        if (ctx->provider) {
            ctx->provider->d->activeCancellables.remove(ctx->cancellable);
            ctx->provider->finishOp(ctx->id, ctx->op, ok != FALSE, errMsg);
        }
        delete ctx;
    }

    static void onVolumeMountDone(GObject *src, GAsyncResult *res, gpointer userData) {
        GError *err = nullptr;
        const gboolean ok = g_volume_mount_finish(G_VOLUME(src), res, &err);
        completeOp(static_cast<OpContext *>(userData), ok, err);
    }

    static void onFileMountDone(GObject *src, GAsyncResult *res, gpointer userData) {
        auto *ctx = static_cast<OpContext *>(userData);
        GError *err = nullptr;
        gboolean ok = g_file_mount_enclosing_volume_finish(G_FILE(src), res, &err);
        if (!ok && err && g_error_matches(err, G_IO_ERROR, G_IO_ERROR_ALREADY_MOUNTED)) {
            g_error_free(err);
            err = nullptr;
            ok = TRUE;
        }
        if (ok && ctx->provider) {
            if (GMount *mnt = g_file_find_enclosing_mount(G_FILE(src), nullptr, nullptr))
                ctx->provider->d->setJustMounted(ctx->provider, ctx->id, mnt);
        }
        completeOp(ctx, ok, err);
    }

    static void onMountUnmountDone(GObject *src, GAsyncResult *res, gpointer userData) {
        GError *err = nullptr;
        const gboolean ok = g_mount_unmount_with_operation_finish(G_MOUNT(src), res, &err);
        completeOp(static_cast<OpContext *>(userData), ok, err);
    }

    static void onDriveStopDone(GObject *src, GAsyncResult *res, gpointer userData) {
        GError *err = nullptr;
        const gboolean ok = g_drive_stop_finish(G_DRIVE(src), res, &err);
        completeOp(static_cast<OpContext *>(userData), ok, err);
    }

    static void onMountEjectDone(GObject *src, GAsyncResult *res, gpointer userData) {
        GError *err = nullptr;
        const gboolean ok = g_mount_eject_with_operation_finish(G_MOUNT(src), res, &err);
        completeOp(static_cast<OpContext *>(userData), ok, err);
    }

    static void onVolumeEjectDone(GObject *src, GAsyncResult *res, gpointer userData) {
        GError *err = nullptr;
        const gboolean ok = g_volume_eject_with_operation_finish(G_VOLUME(src), res, &err);
        completeOp(static_cast<OpContext *>(userData), ok, err);
    }

    static void onDriveEjectDone(GObject *src, GAsyncResult *res, gpointer userData) {
        GError *err = nullptr;
        const gboolean ok = g_drive_eject_with_operation_finish(G_DRIVE(src), res, &err);
        completeOp(static_cast<OpContext *>(userData), ok, err);
    }
};

GioMountProvider::GioMountProvider(QObject *parent)
    : MountProvider(parent), d(std::make_unique<Impl>()) {
    registerUdisksMetaTypes();
    m_refreshTimer.setSingleShot(true);
    m_refreshTimer.setInterval(50);
    connect(&m_refreshTimer, &QTimer::timeout, this, &GioMountProvider::rebuild);

    d->monitor = g_volume_monitor_get();
    static const char *const monitorSignals[] = {
        "volume-added", "volume-changed", "volume-removed",
        "mount-added", "mount-changed", "mount-removed",
        "drive-connected", "drive-changed", "drive-disconnected"
    };
    for (const char *sig : monitorSignals) {
        d->signalIds.append(
            g_signal_connect(d->monitor, sig, G_CALLBACK(Impl::onMonitorEvent), this));
    }

    rebuild();
}

GioMountProvider::~GioMountProvider() {
    m_refreshTimer.stop();
    for (GCancellable *c : std::as_const(d->activeCancellables))
        g_cancellable_cancel(c);
    d->activeCancellables.clear();
    d->clearJustMounted();

    if (d->monitor) {
        for (gulong id : std::as_const(d->signalIds))
            g_signal_handler_disconnect(d->monitor, id);
        d->signalIds.clear();
        g_object_unref(d->monitor);
        d->monitor = nullptr;
    }
    d->entries.clear();
}

void GioMountProvider::setConfig(const QSet<QString> &remountUuids,
                                 const QList<mounts::SavedShare> &savedShares) {
    m_remountUuids = remountUuids;
    m_savedShares = savedShares;
    rebuild();
}

void GioMountProvider::setMountPoint(const QString &id, const QString &mountPoint,
                                     std::function<void(bool ok, const QString &error, bool cancelled)> callback) {
    auto it = d->entries.constFind(id);
    if (it == d->entries.constEnd() || it->blockObjectPath.isEmpty() || !it->item.canEditMountPoint
        || it->item.uuid.isEmpty()) {
        callback(false, tr("Custom mount points are not supported for this device."), false);
        return;
    }

    QString err;
    const QString normalized = mountPoint.trimmed().isEmpty()
        ? QString()
        : mounts::normalizeMountPoint(mountPoint, &err);
    if (!mountPoint.trimmed().isEmpty() && normalized.isEmpty()) {
        callback(false, err, false);
        return;
    }

    UDisksConfigItem oldFstab;
    int fstabCount = 0;
    if (!readUdisksFstab(it->blockObjectPath, &oldFstab, &fstabCount)) {
        callback(false, tr("Could not query UDisks2 configuration for this drive."), false);
        return;
    }
    if (fstabCount > 1) {
        callback(false, tr("This drive has multiple /etc/fstab entries and cannot be edited here."), false);
        return;
    }

    QDBusMessage msg;
    if (normalized.isEmpty()) {
        if (fstabCount == 0) {
            callback(true, QString(), false);
            return;
        }
        msg = QDBusMessage::createMethodCall(
            QLatin1String(kUdisksService), it->blockObjectPath,
            QLatin1String(kUdisksBlockIface), QStringLiteral("RemoveConfigurationItem"));
        msg << QVariant::fromValue(oldFstab) << QVariantMap();
    } else if (fstabCount == 0) {
        UDisksConfigItem newFstab;
        newFstab.type = QStringLiteral("fstab");
        newFstab.details.insert(QStringLiteral("fsname"), toCstrBytes(QStringLiteral("UUID=") + it->item.uuid));
        newFstab.details.insert(QStringLiteral("dir"), toCstrBytes(normalized));
        newFstab.details.insert(QStringLiteral("type"), toCstrBytes(QStringLiteral("auto")));
        newFstab.details.insert(QStringLiteral("opts"),
                                toCstrBytes(QStringLiteral("nosuid,nodev,nofail,noauto,x-gvfs-show")));
        newFstab.details.insert(QStringLiteral("freq"), qint32(0));
        newFstab.details.insert(QStringLiteral("passno"), qint32(0));

        msg = QDBusMessage::createMethodCall(
            QLatin1String(kUdisksService), it->blockObjectPath,
            QLatin1String(kUdisksBlockIface), QStringLiteral("AddConfigurationItem"));
        msg << QVariant::fromValue(newFstab) << QVariantMap();
    } else {
        const QString existingDir = cstrToQString(oldFstab.details.value(QStringLiteral("dir")).toByteArray());
        if (existingDir == normalized) {
            callback(true, QString(), false);
            return;
        }
        UDisksConfigItem newFstab = oldFstab;
        newFstab.details.insert(QStringLiteral("dir"), toCstrBytes(normalized));

        msg = QDBusMessage::createMethodCall(
            QLatin1String(kUdisksService), it->blockObjectPath,
            QLatin1String(kUdisksBlockIface), QStringLiteral("UpdateConfigurationItem"));
        msg << QVariant::fromValue(oldFstab) << QVariant::fromValue(newFstab) << QVariantMap();
    }

    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::systemBus().asyncCall(msg, kUdisksConfigureTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, cb = std::move(callback)](QDBusPendingCallWatcher *w) {
        const QDBusMessage reply = w->reply();
        w->deleteLater();
        if (reply.type() == QDBusMessage::ErrorMessage) {
            const bool cancelled = reply.errorName().contains(QLatin1String("NotAuthorizedDismissed"));
            cb(false, cancelled ? QString() : reply.errorMessage(), cancelled);
            return;
        }
        rebuild();
        cb(true, QString(), false);
    });
}

QList<mounts::MountItem> GioMountProvider::items() const {
    QList<mounts::MountItem> out;
    out.reserve(d->order.size());
    for (const QString &id : d->order) {
        auto it = d->entries.constFind(id);
        if (it == d->entries.constEnd())
            continue;
        mounts::MountItem item = it->item;
        // Refresh free space for local mounts on query (fast statvfs, never touches network mounts).
        if (item.mounted && !item.mountPath.isEmpty() && !item.isNetwork()
            && item.kind != QLatin1String("device")) {
            QStorageInfo info(item.mountPath);
            if (info.isValid() && info.bytesTotal() > 0) {
                item.totalBytes = info.bytesTotal();
                item.freeBytes = info.bytesAvailable();
                item.subtitle = formatCapacitySubtitle(item.freeBytes, item.totalBytes);
            }
        }
        out.append(std::move(item));
    }
    return out;
}

void GioMountProvider::scheduleRefresh() {
    m_refreshTimer.start();
}

void GioMountProvider::setBusy(const QString &id, bool busy) {
    if (busy)
        m_busyIds.insert(id);
    else
        m_busyIds.remove(id);

    auto it = d->entries.find(id);
    if (it != d->entries.end()) {
        it->item.busy = busy;
        emit itemsChanged();
    }
}

void GioMountProvider::finishOp(const QString &id, const QString &op, bool ok, const QString &error) {
    m_busyIds.remove(id);
    rebuild();
    emit operationFinished(id, op, ok, error);
}

void GioMountProvider::rebuild() {
    QHash<QString, Impl::Entry> nextEntries;
    QStringList nextOrder;
    QSet<GMount *> seenMounts;

    // 1. Enumerate volumes (removable drives, LUKS, optical, MTP, user-visible fstab).
    const QSet<QString> sshfsPaths = SshfsMountProvider::readActiveSshfsMountPaths();
    GList *volumes = g_volume_monitor_get_volumes(d->monitor);
    for (GList *l = volumes; l; l = l->next) {
        GVolume *vol = G_VOLUME(l->data);
        GMount *mnt = g_volume_get_mount(vol);
        if (mnt && g_mount_is_shadowed(mnt)) {
            g_object_unref(mnt);
            continue;
        }
        if (mnt)
            seenMounts.insert(mnt);

        GDrive *drv = g_volume_get_drive(vol);

        const QString uuid = takeGString(g_volume_get_identifier(vol, G_VOLUME_IDENTIFIER_KIND_UUID));
        const QString unixDev = takeGString(g_volume_get_identifier(vol, G_VOLUME_IDENTIFIER_KIND_UNIX_DEVICE));
        QString activationUri;
        if (GFile *actRoot = g_volume_get_activation_root(vol)) {
            activationUri = takeGString(g_file_get_uri(actRoot));
            g_object_unref(actRoot);
        }

        QString id;
        if (!uuid.isEmpty())
            id = QStringLiteral("gio:vol:uuid:") + uuid;
        else if (!unixDev.isEmpty())
            id = QStringLiteral("gio:vol:dev:") + unixDev;
        else if (!activationUri.isEmpty())
            id = QStringLiteral("gio:vol:uri:") + activationUri;
        else
            id = QStringLiteral("gio:vol:ptr:") + QString::number(reinterpret_cast<quintptr>(vol), 16);

        if (nextEntries.contains(id)) {
            if (mnt) g_object_unref(mnt);
            if (drv) g_object_unref(drv);
            continue;
        }

        mounts::MountItem item;
        item.id = id;
        item.uuid = uuid;
        item.name = takeGString(mnt ? g_mount_get_name(mnt) : g_volume_get_name(vol));
        item.mounted = (mnt != nullptr);
        item.busy = m_busyIds.contains(id);
        item.canMount = !item.mounted && (g_volume_can_mount(vol) != FALSE);
        item.canUnmount = mnt && (g_mount_can_unmount(mnt) != FALSE);
        item.mountAtLogin = !uuid.isEmpty() && m_remountUuids.contains(uuid);

        const bool driveRemovable = drv && (g_drive_is_removable(drv) || g_drive_is_media_removable(drv)
                                            || g_drive_can_stop(drv) || g_drive_can_eject(drv));
        item.canEject = (drv && (g_drive_can_stop(drv) || g_drive_can_eject(drv)))
                        || (mnt && g_mount_can_eject(mnt))
                        || (g_volume_can_eject(vol) != FALSE);

        QString scheme;
        if (mnt) {
            if (GFile *root = g_mount_get_root(mnt)) {
                item.uri = takeGString(g_file_get_uri(root));
                item.mountPath = takeGString(g_file_get_path(root));
                scheme = takeGString(g_file_get_uri_scheme(root));
                g_object_unref(root);
            }
        } else if (!activationUri.isEmpty()) {
            item.uri = activationUri;
            scheme = QUrl(activationUri).scheme();
        }

        if (isIgnoredVirtualScheme(scheme)
            || (item.mounted && uuid.isEmpty() && unixDev.isEmpty()
                && (scheme.isEmpty() || scheme == QLatin1String("file"))
                && !item.mountPath.isEmpty() && sshfsPaths.contains(QDir::cleanPath(item.mountPath)))) {
            if (mnt) g_object_unref(mnt);
            if (drv) g_object_unref(drv);
            continue;
        }

        GIcon *gicon = mnt ? g_mount_get_icon(mnt) : g_volume_get_icon(vol);
        const QString rawIcon = iconNameFromGIcon(gicon, QString());
        if (gicon)
            g_object_unref(gicon);

        if (isNetworkScheme(scheme)) {
            item.kind = QStringLiteral("network");
            item.removable = true;
        } else if (isDeviceScheme(scheme)) {
            item.kind = QStringLiteral("device");
            item.removable = true;
        } else if (rawIcon.contains(QLatin1String("optical")) || rawIcon.contains(QLatin1String("cdrom"))) {
            item.kind = QStringLiteral("optical");
            item.removable = true;
        } else if (!item.mounted && (rawIcon.contains(QLatin1String("encrypted"))
                                     || item.name.contains(QLatin1String("Encrypted"), Qt::CaseInsensitive))) {
            item.kind = QStringLiteral("encrypted");
            item.removable = driveRemovable;
        } else {
            item.kind = QStringLiteral("drive");
            item.removable = driveRemovable;
        }

        item.icon = rawIcon.isEmpty() ? fallbackIconForKind(item.kind) : rawIcon;

        if (item.mounted) {
            if (!item.mountPath.isEmpty() && (scheme.isEmpty() || scheme == QLatin1String("file"))) {
                QStorageInfo info(item.mountPath);
                if (info.isValid() && info.bytesTotal() > 0) {
                    item.totalBytes = info.bytesTotal();
                    item.freeBytes = info.bytesAvailable();
                    item.subtitle = formatCapacitySubtitle(item.freeBytes, item.totalBytes);
                } else {
                    item.subtitle = item.mountPath;
                }
            } else if (!item.uri.isEmpty()) {
                item.subtitle = mounts::sanitizeUri(item.uri);
            }
        } else if (item.kind == QLatin1String("encrypted")) {
            item.subtitle = tr("Locked");
        } else {
            item.subtitle = tr("Not mounted");
        }

        const QString blockPath = udisksBlockPathForDevice(unixDev);
        if (item.kind == QLatin1String("drive") && !uuid.isEmpty() && !blockPath.isEmpty()) {
            UDisksConfigItem fstabItem;
            int fstabCount = 0;
            if (readUdisksFstab(blockPath, &fstabItem, &fstabCount)) {
                if (fstabCount == 0) {
                    item.canEditMountPoint = true;
                } else if (fstabCount == 1) {
                    const QString dir = cstrToQString(fstabItem.details.value(QStringLiteral("dir")).toByteArray());
                    item.configuredMountPoint = dir;
                    item.canEditMountPoint = !mounts::isProtectedMountPoint(dir);
                }
            }
        }

        Impl::Entry entry;
        entry.vol = G_VOLUME(g_object_ref(vol));
        entry.mnt = mnt; // already owned from g_volume_get_mount
        entry.drv = drv; // already owned from g_volume_get_drive
        entry.blockObjectPath = blockPath;
        entry.item = std::move(item);

        nextOrder.append(id);
        nextEntries.insert(id, std::move(entry));
    }
    g_list_free_full(volumes, g_object_unref);

    // 2. Collect standalone mounts with no backing GVolume (GVfs smb://, sftp://, dav://, ftp://, etc.).
    struct StandaloneMount {
        GMount *mnt = nullptr;
        GFile *root = nullptr;
        QString uri;
        QString path;
        QString scheme;
    };
    QList<StandaloneMount> standaloneMounts;

    GList *mountsList = g_volume_monitor_get_mounts(d->monitor);
    for (GList *l = mountsList; l; l = l->next) {
        GMount *mnt = G_MOUNT(l->data);
        if (g_mount_is_shadowed(mnt) || seenMounts.contains(mnt))
            continue;
        if (GVolume *vol = g_mount_get_volume(mnt)) {
            g_object_unref(vol);
            continue;
        }

        GFile *root = g_mount_get_root(mnt);
        if (!root)
            continue;
        const QString uri = takeGString(g_file_get_uri(root));
        const QString path = takeGString(g_file_get_path(root));
        const QString scheme = takeGString(g_file_get_uri_scheme(root));
        if (uri.isEmpty() || isIgnoredVirtualScheme(scheme)
            || ((scheme.isEmpty() || scheme == QLatin1String("file"))
                && !path.isEmpty() && sshfsPaths.contains(QDir::cleanPath(path)))) {
            g_object_unref(root);
            continue;
        }

        standaloneMounts.append({mnt, root, uri, path, scheme});
    }

    // 3. Emit saved GVfs shares, merging with any matching active standalone mount.
    QSet<GMount *> claimedBySaved;
    for (const mounts::SavedShare &share : std::as_const(m_savedShares)) {
        const QString id = QStringLiteral("gio:saved:") + share.id;
        if (nextEntries.contains(id))
            continue;

        GFile *savedFile = g_file_new_for_uri(share.uri.toUtf8().constData());
        GMount *matchedMnt = nullptr;
        QString fallbackRootPath;

        for (const StandaloneMount &sm : std::as_const(standaloneMounts)) {
            if ((savedFile && (g_file_equal(savedFile, sm.root) || g_file_has_prefix(savedFile, sm.root)))
                || mounts::urisMatchOrEnclose(share.uri, sm.uri)) {
                matchedMnt = sm.mnt;
                fallbackRootPath = sm.path;
                claimedBySaved.insert(sm.mnt);
                d->dropJustMounted(id);
                break;
            }
        }

        if (!matchedMnt) {
            if (GMount *recent = d->justMounted.value(id, nullptr)) {
                if (!g_mount_is_shadowed(recent)) {
                    matchedMnt = recent;
                    if (GFile *r = g_mount_get_root(recent)) {
                        fallbackRootPath = takeGString(g_file_get_path(r));
                        g_object_unref(r);
                    }
                } else {
                    d->dropJustMounted(id);
                }
            }
        }

        mounts::MountItem item;
        item.id = id;
        item.kind = QStringLiteral("network");
        item.name = share.name.isEmpty() ? mounts::defaultShareName(share.uri) : share.name;
        item.uri = share.uri;
        item.saved = true;
        item.removable = true;
        item.mountAtLogin = share.mountAtLogin;
        item.busy = m_busyIds.contains(id);

        Impl::Entry entry;
        entry.savedUri = share.uri;

        if (matchedMnt) {
            item.mounted = true;
            item.canMount = false;
            item.canUnmount = (g_mount_can_unmount(matchedMnt) != FALSE);
            item.canEject = false;
            QString localPath = savedFile ? takeGString(g_file_get_path(savedFile)) : QString();
            item.mountPath = localPath.isEmpty() ? fallbackRootPath : localPath;
            GIcon *gicon = g_mount_get_icon(matchedMnt);
            item.icon = iconNameFromGIcon(gicon, QStringLiteral("folder-remote"));
            if (gicon)
                g_object_unref(gicon);
            item.subtitle = mounts::sanitizeUri(share.uri);
            entry.mnt = G_MOUNT(g_object_ref(matchedMnt));
        } else {
            item.mounted = false;
            item.canMount = true;
            item.canUnmount = false;
            item.canEject = false;
            item.icon = QStringLiteral("folder-remote");
            item.subtitle = tr("Not connected");
        }

        if (savedFile)
            g_object_unref(savedFile);

        entry.item = std::move(item);
        nextOrder.append(id);
        nextEntries.insert(id, std::move(entry));
    }

    // 4. Emit remaining unclaimed standalone mounts.
    for (const StandaloneMount &sm : std::as_const(standaloneMounts)) {
        if (claimedBySaved.contains(sm.mnt))
            continue;

        const QString id = QStringLiteral("gio:mnt:") + sm.uri;
        if (nextEntries.contains(id))
            continue;

        mounts::MountItem item;
        item.id = id;
        item.name = takeGString(g_mount_get_name(sm.mnt));
        item.uri = sm.uri;
        item.mountPath = sm.path;
        item.mounted = true;
        item.busy = m_busyIds.contains(id);
        item.canUnmount = (g_mount_can_unmount(sm.mnt) != FALSE);
        item.canEject = (g_mount_can_eject(sm.mnt) != FALSE);
        item.removable = true;

        if (isNetworkScheme(sm.scheme))
            item.kind = QStringLiteral("network");
        else if (isDeviceScheme(sm.scheme))
            item.kind = QStringLiteral("device");
        else
            item.kind = QStringLiteral("drive");

        GIcon *gicon = g_mount_get_icon(sm.mnt);
        item.icon = iconNameFromGIcon(gicon, fallbackIconForKind(item.kind));
        if (gicon)
            g_object_unref(gicon);

        if (item.kind == QLatin1String("network")) {
            item.subtitle = mounts::sanitizeUri(sm.uri);
        } else if (!sm.path.isEmpty() && sm.scheme == QLatin1String("file")) {
            QStorageInfo info(sm.path);
            if (info.isValid() && info.bytesTotal() > 0) {
                item.totalBytes = info.bytesTotal();
                item.freeBytes = info.bytesAvailable();
                item.subtitle = formatCapacitySubtitle(item.freeBytes, item.totalBytes);
            } else {
                item.subtitle = sm.path;
            }
        } else {
            item.subtitle = mounts::sanitizeUri(sm.uri);
        }

        Impl::Entry entry;
        entry.mnt = G_MOUNT(g_object_ref(sm.mnt));
        entry.drv = g_mount_get_drive(sm.mnt);
        entry.item = std::move(item);

        nextOrder.append(id);
        nextEntries.insert(id, std::move(entry));
    }

    for (const StandaloneMount &sm : std::as_const(standaloneMounts))
        g_object_unref(sm.root);
    g_list_free_full(mountsList, g_object_unref);

    // 5. OS root volume (and separate /home partition if on a different device), omitted by GVfs.
    auto addSystemStorage = [&](const QString &id, const QStorageInfo &info, const QString &fallbackName) {
        if (!info.isValid() || !info.isReady() || info.bytesTotal() <= 0 || nextEntries.contains(id))
            return;
        mounts::MountItem item;
        item.id = id;
        item.kind = QStringLiteral("system");
        item.name = info.name().isEmpty() ? fallbackName : info.name();
        item.icon = QStringLiteral("drive-harddisk");
        item.mountPath = info.rootPath();
        item.uri = QUrl::fromLocalFile(info.rootPath()).toString();
        item.totalBytes = info.bytesTotal();
        item.freeBytes = info.bytesAvailable();
        item.subtitle = formatCapacitySubtitle(item.freeBytes, item.totalBytes);
        item.mounted = true;

        Impl::Entry entry;
        entry.item = std::move(item);
        nextOrder.append(id);
        nextEntries.insert(id, std::move(entry));
    };

    const QStorageInfo rootInfo = QStorageInfo::root();
    addSystemStorage(QStringLiteral("gio:sys:root"), rootInfo, tr("File System"));

    const QStorageInfo homeInfo(QDir::homePath());
    if (homeInfo.isValid() && homeInfo.rootPath() != rootInfo.rootPath()
        && homeInfo.device() != rootInfo.device()) {
        bool alreadyListed = false;
        for (const auto &e : std::as_const(nextEntries)) {
            if (e.item.mountPath == homeInfo.rootPath()) {
                alreadyListed = true;
                break;
            }
        }
        if (!alreadyListed)
            addSystemStorage(QStringLiteral("gio:sys:home"), homeInfo, tr("Home"));
    }

    d->entries = std::move(nextEntries);
    d->order = std::move(nextOrder);
    emit itemsChanged();
}

void GioMountProvider::mount(const QString &id) {
    auto it = d->entries.find(id);
    if (it == d->entries.end() || it->item.mounted || m_busyIds.contains(id))
        return;

    if (it->vol) {
        auto *ctx = d->startOp(this, id, QStringLiteral("mount"), true);
        g_volume_mount(it->vol, G_MOUNT_MOUNT_NONE, ctx->mountOp, ctx->cancellable,
                       Impl::onVolumeMountDone, ctx);
        return;
    }

    if (!it->savedUri.isEmpty()) {
        GFile *file = g_file_new_for_uri(it->savedUri.toUtf8().constData());
        if (!file)
            return;
        auto *ctx = d->startOp(this, id, QStringLiteral("mount"), true);
        g_file_mount_enclosing_volume(file, G_MOUNT_MOUNT_NONE, ctx->mountOp, ctx->cancellable,
                                      Impl::onFileMountDone, ctx);
        g_object_unref(file);
    }
}

void GioMountProvider::unmount(const QString &id) {
    auto it = d->entries.find(id);
    if (it == d->entries.end() || !it->mnt || m_busyIds.contains(id))
        return;

    d->dropJustMounted(id);
    auto *ctx = d->startOp(this, id, QStringLiteral("unmount"), true);
    g_mount_unmount_with_operation(it->mnt, G_MOUNT_UNMOUNT_NONE, ctx->mountOp, ctx->cancellable,
                                   Impl::onMountUnmountDone, ctx);
}

void GioMountProvider::eject(const QString &id) {
    auto it = d->entries.find(id);
    if (it == d->entries.end() || m_busyIds.contains(id))
        return;

    // Prefer Drive.Stop (UDisks2 Drive.PowerOff) for USB drives so all partitions unmount and power down.
    if (it->drv && g_drive_can_stop(it->drv)) {
        auto *ctx = d->startOp(this, id, QStringLiteral("eject"), true);
        g_drive_stop(it->drv, G_MOUNT_UNMOUNT_NONE, ctx->mountOp, ctx->cancellable,
                     Impl::onDriveStopDone, ctx);
        return;
    }
    if (it->mnt && g_mount_can_eject(it->mnt)) {
        auto *ctx = d->startOp(this, id, QStringLiteral("eject"), true);
        g_mount_eject_with_operation(it->mnt, G_MOUNT_UNMOUNT_NONE, ctx->mountOp, ctx->cancellable,
                                     Impl::onMountEjectDone, ctx);
        return;
    }
    if (it->vol && g_volume_can_eject(it->vol)) {
        auto *ctx = d->startOp(this, id, QStringLiteral("eject"), true);
        g_volume_eject_with_operation(it->vol, G_MOUNT_UNMOUNT_NONE, ctx->mountOp, ctx->cancellable,
                                      Impl::onVolumeEjectDone, ctx);
        return;
    }
    if (it->drv && g_drive_can_eject(it->drv)) {
        auto *ctx = d->startOp(this, id, QStringLiteral("eject"), true);
        g_drive_eject_with_operation(it->drv, G_MOUNT_UNMOUNT_NONE, ctx->mountOp, ctx->cancellable,
                                     Impl::onDriveEjectDone, ctx);
        return;
    }
    unmount(id);
}
