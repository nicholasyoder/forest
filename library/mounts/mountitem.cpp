// SPDX-License-Identifier: LGPL-3.0-or-later

#include "mountitem.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace mounts {

QString toJson(const QList<MountItem> &items) {
    QJsonArray arr;
    for (const MountItem &it : items) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), it.id);
        obj.insert(QStringLiteral("kind"), it.kind);
        obj.insert(QStringLiteral("name"), it.name);
        obj.insert(QStringLiteral("subtitle"), it.subtitle);
        obj.insert(QStringLiteral("icon"), it.icon);
        obj.insert(QStringLiteral("uuid"), it.uuid);
        obj.insert(QStringLiteral("uri"), it.uri);
        obj.insert(QStringLiteral("mountPath"), it.mountPath);
        obj.insert(QStringLiteral("configuredMountPoint"), it.configuredMountPoint);
        obj.insert(QStringLiteral("totalBytes"), it.totalBytes);
        obj.insert(QStringLiteral("freeBytes"), it.freeBytes);
        obj.insert(QStringLiteral("mounted"), it.mounted);
        obj.insert(QStringLiteral("busy"), it.busy);
        obj.insert(QStringLiteral("canMount"), it.canMount);
        obj.insert(QStringLiteral("canUnmount"), it.canUnmount);
        obj.insert(QStringLiteral("canEject"), it.canEject);
        obj.insert(QStringLiteral("canEditMountPoint"), it.canEditMountPoint);
        obj.insert(QStringLiteral("removable"), it.removable);
        obj.insert(QStringLiteral("saved"), it.saved);
        obj.insert(QStringLiteral("mountAtLogin"), it.mountAtLogin);
        arr.append(obj);
    }
    return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

QList<MountItem> fromJson(const QString &json) {
    QList<MountItem> items;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isArray())
        return items;

    const QJsonArray arr = doc.array();
    items.reserve(arr.size());
    for (const QJsonValue &val : arr) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        MountItem it;
        it.id = obj.value(QStringLiteral("id")).toString();
        it.kind = obj.value(QStringLiteral("kind")).toString();
        it.name = obj.value(QStringLiteral("name")).toString();
        it.subtitle = obj.value(QStringLiteral("subtitle")).toString();
        it.icon = obj.value(QStringLiteral("icon")).toString();
        it.uuid = obj.value(QStringLiteral("uuid")).toString();
        it.uri = obj.value(QStringLiteral("uri")).toString();
        it.mountPath = obj.value(QStringLiteral("mountPath")).toString();
        it.configuredMountPoint = obj.value(QStringLiteral("configuredMountPoint")).toString();
        it.totalBytes = obj.value(QStringLiteral("totalBytes")).toInteger(-1);
        it.freeBytes = obj.value(QStringLiteral("freeBytes")).toInteger(-1);
        it.mounted = obj.value(QStringLiteral("mounted")).toBool(false);
        it.busy = obj.value(QStringLiteral("busy")).toBool(false);
        it.canMount = obj.value(QStringLiteral("canMount")).toBool(false);
        it.canUnmount = obj.value(QStringLiteral("canUnmount")).toBool(false);
        it.canEject = obj.value(QStringLiteral("canEject")).toBool(false);
        it.canEditMountPoint = obj.value(QStringLiteral("canEditMountPoint")).toBool(false);
        it.removable = obj.value(QStringLiteral("removable")).toBool(false);
        it.saved = obj.value(QStringLiteral("saved")).toBool(false);
        it.mountAtLogin = obj.value(QStringLiteral("mountAtLogin")).toBool(false);
        if (!it.id.isEmpty())
            items.append(std::move(it));
    }
    return items;
}

} // namespace mounts
