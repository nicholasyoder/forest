// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MOUNTITEM_H
#define MOUNTITEM_H

#include <QList>
#include <QString>

namespace mounts {

inline constexpr const char *dbus_service = "org.forest";
inline constexpr const char *dbus_path = "/org/forest/mounts";
inline constexpr const char *dbus_interface = "org.forest.mounts";
inline constexpr const char *settings_path = "system/mounts";

struct MountItem {
    QString id;
    QString kind;      // "system", "drive", "optical", "encrypted", "device", "network", "sshfs"
    QString name;
    QString subtitle;
    QString icon;
    QString uuid;
    QString uri;
    QString mountPath;
    QString configuredMountPoint;
    qint64 totalBytes = -1;
    qint64 freeBytes = -1;
    bool mounted = false;
    bool busy = false;
    bool canMount = false;
    bool canUnmount = false;
    bool canEject = false;
    bool canEditMountPoint = false;
    bool removable = false;
    bool saved = false;
    bool mountAtLogin = false;

    bool isNetwork() const {
        return kind == QLatin1String("network") || kind == QLatin1String("sshfs");
    }
};

QString toJson(const QList<MountItem> &items);
QList<MountItem> fromJson(const QString &json);

} // namespace mounts

#endif // MOUNTITEM_H
