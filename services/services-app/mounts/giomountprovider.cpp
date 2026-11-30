// SPDX-License-Identifier: LGPL-3.0-or-later

#include "giomountprovider.h"
#include "mountauthdialog.h"

#include <QDebug>
#include <QDir>
#include <QHash>
#include <QIcon>
#include <QLocale>
#include <QPointer>
#include <QSet>
#include <QStorageInfo>
#include <QUrl>

// GLib's gdbusintrospection.h names a struct member `signals`.
#ifdef signals
#undef signals
#endif
#include <gio/gio.h>

namespace {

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

QString sanitizeUri(const QString &raw) {
    QUrl url(raw);
    if (!url.isValid())
        return raw;
    url.setPassword(QString());
    return url.toDisplayString();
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
        mounts::MountItem item;

        Entry() = default;
        ~Entry() { clear(); }
        Entry(const Entry &o)
            : vol(o.vol ? G_VOLUME(g_object_ref(o.vol)) : nullptr),
              mnt(o.mnt ? G_MOUNT(g_object_ref(o.mnt)) : nullptr),
              drv(o.drv ? G_DRIVE(g_object_ref(o.drv)) : nullptr),
              item(o.item) {}
        Entry &operator=(const Entry &o) {
            if (this != &o) {
                Entry copy(o);
                *this = std::move(copy);
            }
            return *this;
        }
        Entry(Entry &&o) noexcept
            : vol(o.vol), mnt(o.mnt), drv(o.drv), item(std::move(o.item)) {
            o.vol = nullptr;
            o.mnt = nullptr;
            o.drv = nullptr;
        }
        Entry &operator=(Entry &&o) noexcept {
            if (this != &o) {
                clear();
                vol = o.vol; mnt = o.mnt; drv = o.drv;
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

    if (d->monitor) {
        for (gulong id : std::as_const(d->signalIds))
            g_signal_handler_disconnect(d->monitor, id);
        d->signalIds.clear();
        g_object_unref(d->monitor);
        d->monitor = nullptr;
    }
    d->entries.clear();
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

        if (isIgnoredVirtualScheme(scheme)) {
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
                item.subtitle = sanitizeUri(item.uri);
            }
        } else if (item.kind == QLatin1String("encrypted")) {
            item.subtitle = tr("Locked");
        } else {
            item.subtitle = tr("Not mounted");
        }

        Impl::Entry entry;
        entry.vol = G_VOLUME(g_object_ref(vol));
        entry.mnt = mnt; // already owned from g_volume_get_mount
        entry.drv = drv; // already owned from g_volume_get_drive
        entry.item = std::move(item);

        nextOrder.append(id);
        nextEntries.insert(id, std::move(entry));
    }
    g_list_free_full(volumes, g_object_unref);

    // 2. Standalone mounts with no backing GVolume (GVfs smb://, sftp://, dav://, ftp://, etc.).
    GList *mounts = g_volume_monitor_get_mounts(d->monitor);
    for (GList *l = mounts; l; l = l->next) {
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
        g_object_unref(root);

        if (uri.isEmpty() || isIgnoredVirtualScheme(scheme))
            continue;

        const QString id = QStringLiteral("gio:mnt:") + uri;
        if (nextEntries.contains(id))
            continue;

        mounts::MountItem item;
        item.id = id;
        item.name = takeGString(g_mount_get_name(mnt));
        item.uri = uri;
        item.mountPath = path;
        item.mounted = true;
        item.busy = m_busyIds.contains(id);
        item.canUnmount = (g_mount_can_unmount(mnt) != FALSE);
        item.canEject = (g_mount_can_eject(mnt) != FALSE);
        item.removable = true;

        if (isNetworkScheme(scheme))
            item.kind = QStringLiteral("network");
        else if (isDeviceScheme(scheme))
            item.kind = QStringLiteral("device");
        else
            item.kind = QStringLiteral("drive");

        GIcon *gicon = g_mount_get_icon(mnt);
        item.icon = iconNameFromGIcon(gicon, fallbackIconForKind(item.kind));
        if (gicon)
            g_object_unref(gicon);

        if (item.kind == QLatin1String("network")) {
            item.subtitle = sanitizeUri(uri);
        } else if (!path.isEmpty() && scheme == QLatin1String("file")) {
            QStorageInfo info(path);
            if (info.isValid() && info.bytesTotal() > 0) {
                item.totalBytes = info.bytesTotal();
                item.freeBytes = info.bytesAvailable();
                item.subtitle = formatCapacitySubtitle(item.freeBytes, item.totalBytes);
            } else {
                item.subtitle = path;
            }
        } else {
            item.subtitle = sanitizeUri(uri);
        }

        Impl::Entry entry;
        entry.mnt = G_MOUNT(g_object_ref(mnt));
        entry.drv = g_mount_get_drive(mnt);
        entry.item = std::move(item);

        nextOrder.append(id);
        nextEntries.insert(id, std::move(entry));
    }
    g_list_free_full(mounts, g_object_unref);

    // 3. OS root volume (and separate /home partition if on a different device), omitted by GVfs.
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
    if (it == d->entries.end() || !it->vol || it->item.mounted || m_busyIds.contains(id))
        return;

    auto *ctx = d->startOp(this, id, QStringLiteral("mount"), true);
    g_volume_mount(it->vol, G_MOUNT_MOUNT_NONE, ctx->mountOp, ctx->cancellable,
                   Impl::onVolumeMountDone, ctx);
}

void GioMountProvider::unmount(const QString &id) {
    auto it = d->entries.find(id);
    if (it == d->entries.end() || !it->mnt || m_busyIds.contains(id))
        return;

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
