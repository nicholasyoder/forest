// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MOUNTSCONFIG_H
#define MOUNTSCONFIG_H

#include <QList>
#include <QString>

namespace mounts {

struct RemountDrive {
    QString uuid;
    QString name;
    QString icon;
};

struct SavedShare {
    QString id;
    QString name;
    QString uri;
    bool mountAtLogin = false;
};

class MountsConfig {
public:
    QList<RemountDrive> remountDrives;
    QList<SavedShare> shares;

    void load();
    bool save() const;

    const RemountDrive *findRemountDrive(const QString &uuid) const;
    RemountDrive *findRemountDrive(const QString &uuid);
    bool hasRemountDrive(const QString &uuid) const { return findRemountDrive(uuid) != nullptr; }

    const SavedShare *findShare(const QString &id) const;
    SavedShare *findShare(const QString &id);

    QString toJson() const;
    static MountsConfig fromJson(const QString &json);
};

bool isSupportedShareScheme(const QString &scheme);
QString sanitizeUri(const QString &raw);
QString normalizeShareUri(const QString &raw, QString *errorOut = nullptr);
QString defaultShareName(const QString &uri);
bool urisMatchOrEnclose(const QString &savedUri, const QString &mountRootUri);
bool isProtectedMountPoint(const QString &path);
QString normalizeMountPoint(const QString &raw, QString *errorOut = nullptr);

} // namespace mounts

#endif // MOUNTSCONFIG_H
