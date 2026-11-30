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

struct SavedSshfs {
    QString id;
    QString name;
    QString host;
    int port = 0; // 0 = default / ~/.ssh/config
    QString user;
    QString remotePath;
    QString mountPoint;
    bool mountAtLogin = false;
};

class MountsConfig {
public:
    QList<RemountDrive> remountDrives;
    QList<SavedShare> shares;
    QList<SavedSshfs> sshfsMounts;

    void load();
    bool save() const;

    const RemountDrive *findRemountDrive(const QString &uuid) const;
    RemountDrive *findRemountDrive(const QString &uuid);
    bool hasRemountDrive(const QString &uuid) const { return findRemountDrive(uuid) != nullptr; }

    const SavedShare *findShare(const QString &id) const;
    SavedShare *findShare(const QString &id);

    const SavedSshfs *findSshfs(const QString &id) const;
    SavedSshfs *findSshfs(const QString &id);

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

QString normalizeSshfsHost(const QString &raw, QString *errorOut = nullptr);
QString normalizeSshfsUser(const QString &raw, QString *errorOut = nullptr);
QString normalizeSshfsRemotePath(const QString &raw, QString *errorOut = nullptr);
QString normalizeSshfsMountPoint(const QString &raw, QString *errorOut = nullptr);
QString formatSshfsRemote(const QString &user, const QString &host, const QString &remotePath);
bool parseSshfsRemote(const QString &source, QString *userOut, QString *hostOut, QString *remotePathOut);
QString defaultSshfsName(const QString &host, const QString &remotePath, const QString &mountPoint = {});
QString shortenHomePath(const QString &path);

} // namespace mounts

#endif // MOUNTSCONFIG_H
