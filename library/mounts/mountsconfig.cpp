// SPDX-License-Identifier: LGPL-3.0-or-later

#include "mountsconfig.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QSettings>
#include <QUrl>

namespace mounts {

namespace {

int defaultPortForScheme(const QString &scheme) {
    if (scheme == QLatin1String("smb")) return 445;
    if (scheme == QLatin1String("sftp") || scheme == QLatin1String("ssh")) return 22;
    if (scheme == QLatin1String("dav")) return 80;
    if (scheme == QLatin1String("davs")) return 443;
    if (scheme == QLatin1String("ftp")) return 21;
    if (scheme == QLatin1String("ftps")) return 990;
    if (scheme == QLatin1String("nfs")) return 2049;
    return -1;
}

QString canonicalScheme(const QString &scheme) {
    const QString lower = scheme.toLower();
    if (lower == QLatin1String("ssh"))
        return QStringLiteral("sftp");
    return lower;
}

QString trimTrailingSlashes(QString path) {
    while (path.size() > 1 && path.endsWith(QLatin1Char('/')))
        path.chop(1);
    if (path.isEmpty())
        path = QStringLiteral("/");
    return path;
}

QString stripUriPassword(const QString &raw) {
    QUrl url(raw);
    if (!url.isValid())
        return raw;
    url.setPassword(QString());
    return url.toString(QUrl::FullyEncoded);
}

} // namespace

void MountsConfig::load() {
    remountDrives.clear();
    shares.clear();
    sshfsMounts.clear();

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Mounts"));

    const int driveCount = settings.beginReadArray(QStringLiteral("remount_drives"));
    QSet<QString> seenUuids;
    for (int i = 0; i < driveCount; ++i) {
        settings.setArrayIndex(i);
        RemountDrive drv;
        drv.uuid = settings.value(QStringLiteral("uuid")).toString().trimmed();
        drv.name = settings.value(QStringLiteral("name")).toString();
        drv.icon = settings.value(QStringLiteral("icon")).toString();
        if (!drv.uuid.isEmpty() && !seenUuids.contains(drv.uuid)) {
            seenUuids.insert(drv.uuid);
            remountDrives.append(std::move(drv));
        }
    }
    settings.endArray();

    const int shareCount = settings.beginReadArray(QStringLiteral("shares"));
    QSet<QString> seenShareIds;
    for (int i = 0; i < shareCount; ++i) {
        settings.setArrayIndex(i);
        SavedShare share;
        share.id = settings.value(QStringLiteral("id")).toString().trimmed();
        share.name = settings.value(QStringLiteral("name")).toString().trimmed();
        share.uri = normalizeShareUri(settings.value(QStringLiteral("uri")).toString());
        share.mountAtLogin = settings.value(QStringLiteral("mount_at_login"), false).toBool();
        if (!share.id.isEmpty() && !share.uri.isEmpty() && !seenShareIds.contains(share.id)) {
            if (share.name.isEmpty())
                share.name = defaultShareName(share.uri);
            seenShareIds.insert(share.id);
            shares.append(std::move(share));
        }
    }
    settings.endArray();

    const int sshfsCount = settings.beginReadArray(QStringLiteral("sshfs_mounts"));
    QSet<QString> seenSshfsIds;
    for (int i = 0; i < sshfsCount; ++i) {
        settings.setArrayIndex(i);
        SavedSshfs entry;
        entry.id = settings.value(QStringLiteral("id")).toString().trimmed();
        entry.name = settings.value(QStringLiteral("name")).toString().trimmed();
        entry.host = normalizeSshfsHost(settings.value(QStringLiteral("host")).toString());
        entry.port = qBound(0, settings.value(QStringLiteral("port"), 0).toInt(), 65535);
        QString userErr;
        entry.user = normalizeSshfsUser(settings.value(QStringLiteral("user")).toString(), &userErr);
        QString pathErr;
        entry.remotePath = normalizeSshfsRemotePath(
            settings.value(QStringLiteral("remote_path")).toString(), &pathErr);
        entry.mountPoint = normalizeSshfsMountPoint(settings.value(QStringLiteral("mount_point")).toString());
        entry.mountAtLogin = settings.value(QStringLiteral("mount_at_login"), false).toBool();
        if (!entry.id.isEmpty() && !entry.host.isEmpty() && !entry.mountPoint.isEmpty()
            && userErr.isEmpty() && pathErr.isEmpty() && !seenSshfsIds.contains(entry.id)) {
            if (entry.name.isEmpty())
                entry.name = defaultSshfsName(entry.host, entry.remotePath, entry.mountPoint);
            seenSshfsIds.insert(entry.id);
            sshfsMounts.append(std::move(entry));
        }
    }
    settings.endArray();
}

bool MountsConfig::save() const {
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Mounts"));

    settings.remove(QStringLiteral("remount_drives"));
    settings.beginWriteArray(QStringLiteral("remount_drives"), remountDrives.size());
    for (int i = 0; i < remountDrives.size(); ++i) {
        const RemountDrive &drv = remountDrives.at(i);
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("uuid"), drv.uuid);
        settings.setValue(QStringLiteral("name"), drv.name);
        if (!drv.icon.isEmpty())
            settings.setValue(QStringLiteral("icon"), drv.icon);
    }
    settings.endArray();

    settings.remove(QStringLiteral("shares"));
    settings.beginWriteArray(QStringLiteral("shares"), shares.size());
    for (int i = 0; i < shares.size(); ++i) {
        const SavedShare &share = shares.at(i);
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("id"), share.id);
        settings.setValue(QStringLiteral("name"), share.name);
        settings.setValue(QStringLiteral("uri"), stripUriPassword(share.uri));
        settings.setValue(QStringLiteral("mount_at_login"), share.mountAtLogin);
    }
    settings.endArray();

    settings.remove(QStringLiteral("sshfs_mounts"));
    settings.beginWriteArray(QStringLiteral("sshfs_mounts"), sshfsMounts.size());
    for (int i = 0; i < sshfsMounts.size(); ++i) {
        const SavedSshfs &entry = sshfsMounts.at(i);
        settings.setArrayIndex(i);
        settings.setValue(QStringLiteral("id"), entry.id);
        settings.setValue(QStringLiteral("name"), entry.name);
        settings.setValue(QStringLiteral("host"), entry.host);
        if (entry.port > 0)
            settings.setValue(QStringLiteral("port"), entry.port);
        if (!entry.user.isEmpty())
            settings.setValue(QStringLiteral("user"), entry.user);
        if (!entry.remotePath.isEmpty())
            settings.setValue(QStringLiteral("remote_path"), entry.remotePath);
        settings.setValue(QStringLiteral("mount_point"), entry.mountPoint);
        settings.setValue(QStringLiteral("mount_at_login"), entry.mountAtLogin);
    }
    settings.endArray();

    settings.sync();
    return settings.status() == QSettings::NoError;
}

const RemountDrive *MountsConfig::findRemountDrive(const QString &uuid) const {
    for (const RemountDrive &drv : remountDrives) {
        if (drv.uuid == uuid)
            return &drv;
    }
    return nullptr;
}

RemountDrive *MountsConfig::findRemountDrive(const QString &uuid) {
    for (RemountDrive &drv : remountDrives) {
        if (drv.uuid == uuid)
            return &drv;
    }
    return nullptr;
}

const SavedShare *MountsConfig::findShare(const QString &id) const {
    for (const SavedShare &share : shares) {
        if (share.id == id)
            return &share;
    }
    return nullptr;
}

SavedShare *MountsConfig::findShare(const QString &id) {
    for (SavedShare &share : shares) {
        if (share.id == id)
            return &share;
    }
    return nullptr;
}

const SavedSshfs *MountsConfig::findSshfs(const QString &id) const {
    for (const SavedSshfs &entry : sshfsMounts) {
        if (entry.id == id)
            return &entry;
    }
    return nullptr;
}

SavedSshfs *MountsConfig::findSshfs(const QString &id) {
    for (SavedSshfs &entry : sshfsMounts) {
        if (entry.id == id)
            return &entry;
    }
    return nullptr;
}

QString MountsConfig::toJson() const {
    QJsonArray drivesArr;
    for (const RemountDrive &drv : remountDrives) {
        QJsonObject obj;
        obj.insert(QStringLiteral("uuid"), drv.uuid);
        obj.insert(QStringLiteral("name"), drv.name);
        obj.insert(QStringLiteral("icon"), drv.icon);
        drivesArr.append(obj);
    }

    QJsonArray sharesArr;
    for (const SavedShare &share : shares) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), share.id);
        obj.insert(QStringLiteral("name"), share.name);
        obj.insert(QStringLiteral("uri"), share.uri);
        obj.insert(QStringLiteral("mountAtLogin"), share.mountAtLogin);
        sharesArr.append(obj);
    }

    QJsonArray sshfsArr;
    for (const SavedSshfs &entry : sshfsMounts) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), entry.id);
        obj.insert(QStringLiteral("name"), entry.name);
        obj.insert(QStringLiteral("host"), entry.host);
        obj.insert(QStringLiteral("port"), entry.port);
        obj.insert(QStringLiteral("user"), entry.user);
        obj.insert(QStringLiteral("remotePath"), entry.remotePath);
        obj.insert(QStringLiteral("mountPoint"), entry.mountPoint);
        obj.insert(QStringLiteral("mountAtLogin"), entry.mountAtLogin);
        sshfsArr.append(obj);
    }

    QJsonObject root;
    root.insert(QStringLiteral("remountDrives"), drivesArr);
    root.insert(QStringLiteral("shares"), sharesArr);
    root.insert(QStringLiteral("sshfsMounts"), sshfsArr);
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

MountsConfig MountsConfig::fromJson(const QString &json) {
    MountsConfig cfg;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject())
        return cfg;

    const QJsonObject root = doc.object();

    const QJsonArray drivesArr = root.value(QStringLiteral("remountDrives")).toArray();
    for (const QJsonValue &val : drivesArr) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        RemountDrive drv;
        drv.uuid = obj.value(QStringLiteral("uuid")).toString();
        drv.name = obj.value(QStringLiteral("name")).toString();
        drv.icon = obj.value(QStringLiteral("icon")).toString();
        if (!drv.uuid.isEmpty())
            cfg.remountDrives.append(std::move(drv));
    }

    const QJsonArray sharesArr = root.value(QStringLiteral("shares")).toArray();
    for (const QJsonValue &val : sharesArr) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        SavedShare share;
        share.id = obj.value(QStringLiteral("id")).toString();
        share.name = obj.value(QStringLiteral("name")).toString();
        share.uri = obj.value(QStringLiteral("uri")).toString();
        share.mountAtLogin = obj.value(QStringLiteral("mountAtLogin")).toBool(false);
        if (!share.id.isEmpty() && !share.uri.isEmpty())
            cfg.shares.append(std::move(share));
    }

    const QJsonArray sshfsArr = root.value(QStringLiteral("sshfsMounts")).toArray();
    for (const QJsonValue &val : sshfsArr) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        SavedSshfs entry;
        entry.id = obj.value(QStringLiteral("id")).toString();
        entry.name = obj.value(QStringLiteral("name")).toString();
        entry.host = obj.value(QStringLiteral("host")).toString();
        entry.port = qBound(0, obj.value(QStringLiteral("port")).toInt(0), 65535);
        entry.user = obj.value(QStringLiteral("user")).toString();
        entry.remotePath = obj.value(QStringLiteral("remotePath")).toString();
        entry.mountPoint = obj.value(QStringLiteral("mountPoint")).toString();
        entry.mountAtLogin = obj.value(QStringLiteral("mountAtLogin")).toBool(false);
        if (!entry.id.isEmpty() && !entry.host.isEmpty() && !entry.mountPoint.isEmpty())
            cfg.sshfsMounts.append(std::move(entry));
    }

    return cfg;
}

bool isSupportedShareScheme(const QString &scheme) {
    static const QSet<QString> supported = {
        QStringLiteral("smb"), QStringLiteral("sftp"), QStringLiteral("ssh"),
        QStringLiteral("dav"), QStringLiteral("davs"), QStringLiteral("ftp"),
        QStringLiteral("ftps"), QStringLiteral("nfs")
    };
    return supported.contains(scheme.toLower());
}

QString sanitizeUri(const QString &raw) {
    QUrl url(raw);
    if (!url.isValid())
        return raw;
    url.setPassword(QString());
    return url.toDisplayString();
}

QString normalizeShareUri(const QString &raw, QString *errorOut) {
    const QString trimmed = raw.trimmed();
    QUrl url(trimmed);
    if (!url.isValid() || url.scheme().isEmpty()) {
        if (errorOut)
            *errorOut = QObject::tr("Enter a valid network address.");
        return QString();
    }

    const QString scheme = url.scheme().toLower();
    if (!isSupportedShareScheme(scheme)) {
        if (errorOut)
            *errorOut = QObject::tr("Unsupported protocol \"%1\".").arg(scheme);
        return QString();
    }
    url.setScheme(scheme);

    if (url.host().trimmed().isEmpty()) {
        if (errorOut)
            *errorOut = QObject::tr("Server address is required.");
        return QString();
    }

    if (scheme == QLatin1String("smb")) {
        QString p = url.path();
        while (p.startsWith(QLatin1Char('/')))
            p.remove(0, 1);
        if (p.isEmpty()) {
            if (errorOut)
                *errorOut = QObject::tr("SMB shares require a share name (e.g. smb://server/share).");
            return QString();
        }
    }

    // Never persist credentials in Mounts.conf; GVfs handles keyring storage.
    url.setPassword(QString());
    if (url.port() == defaultPortForScheme(scheme))
        url.setPort(-1);

    return url.toString(QUrl::FullyEncoded);
}

QString defaultShareName(const QString &uri) {
    const QUrl url(uri);
    if (!url.isValid() || url.host().isEmpty())
        return uri;

    QString path = url.path();
    while (path.endsWith(QLatin1Char('/')))
        path.chop(1);
    while (path.startsWith(QLatin1Char('/')))
        path.remove(0, 1);

    if (!path.isEmpty()) {
        const QString leaf = path.section(QLatin1Char('/'), -1);
        if (!leaf.isEmpty())
            return QObject::tr("%1 on %2").arg(leaf, url.host());
    }
    return url.host();
}

bool urisMatchOrEnclose(const QString &savedUri, const QString &mountRootUri) {
    const QUrl saved(savedUri);
    const QUrl root(mountRootUri);
    if (!saved.isValid() || !root.isValid())
        return false;

    const QString sScheme = canonicalScheme(saved.scheme());
    const QString rScheme = canonicalScheme(root.scheme());
    if (sScheme != rScheme)
        return false;

    if (saved.host().compare(root.host(), Qt::CaseInsensitive) != 0)
        return false;

    const int sPort = saved.port(defaultPortForScheme(sScheme));
    const int rPort = root.port(defaultPortForScheme(rScheme));
    if (sPort != rPort)
        return false;

    if (!saved.userName().isEmpty() && !root.userName().isEmpty()
        && saved.userName() != root.userName())
        return false;

    const QString sPath = trimTrailingSlashes(saved.path());
    const QString rPath = trimTrailingSlashes(root.path());
    if (rPath == QLatin1String("/"))
        return true;
    return sPath == rPath || sPath.startsWith(rPath + QLatin1Char('/'));
}

bool isProtectedMountPoint(const QString &path) {
    const QString cleaned = QDir::cleanPath(path.trimmed());
    static const QSet<QString> protectedPaths = {
        QStringLiteral("/"),     QStringLiteral("/boot"), QStringLiteral("/boot/efi"),
        QStringLiteral("/efi"),  QStringLiteral("/home"), QStringLiteral("/usr"),
        QStringLiteral("/var"),  QStringLiteral("/etc"),  QStringLiteral("/proc"),
        QStringLiteral("/sys"),  QStringLiteral("/dev"),  QStringLiteral("/run"),
        QStringLiteral("/tmp"),  QStringLiteral("/root"), QStringLiteral("/bin"),
        QStringLiteral("/sbin"), QStringLiteral("/lib"),  QStringLiteral("/lib64")
    };
    return protectedPaths.contains(cleaned);
}

QString normalizeMountPoint(const QString &raw, QString *errorOut) {
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
        return QString();

    if (!trimmed.startsWith(QLatin1Char('/'))) {
        if (errorOut)
            *errorOut = QObject::tr("Mount point must be an absolute path starting with '/'.");
        return QString();
    }

    for (const QChar c : trimmed) {
        if (c.isSpace() || c.unicode() < 0x20) {
            if (errorOut)
                *errorOut = QObject::tr("Mount point cannot contain spaces or control characters.");
            return QString();
        }
    }

    const QString cleaned = QDir::cleanPath(trimmed);
    if (isProtectedMountPoint(cleaned)) {
        if (errorOut)
            *errorOut = QObject::tr("\"%1\" is a protected system directory.").arg(cleaned);
        return QString();
    }
    return cleaned;
}

QString normalizeSshfsHost(const QString &raw, QString *errorOut) {
    QString host = raw.trimmed();
    if (host.startsWith(QLatin1Char('[')) && host.endsWith(QLatin1Char(']')) && host.size() >= 2)
        host = host.mid(1, host.size() - 2).trimmed();

    if (host.isEmpty()) {
        if (errorOut)
            *errorOut = QObject::tr("Server address is required.");
        return QString();
    }
    if (host.startsWith(QLatin1Char('-'))) {
        if (errorOut)
            *errorOut = QObject::tr("Server address cannot start with '-'.");
        return QString();
    }

    const bool hasColon = host.contains(QLatin1Char(':'));
    bool inScope = false;
    for (const QChar c : host) {
        if (c.isSpace() || c.unicode() < 0x20 || c.unicode() == 0x7f
            || c == QLatin1Char('/') || c == QLatin1Char('@')
            || c == QLatin1Char('[') || c == QLatin1Char(']')) {
            if (errorOut)
                *errorOut = QObject::tr("Enter a valid server address.");
            return QString();
        }
        if (hasColon) {
            if (c == QLatin1Char('%')) {
                inScope = true;
            } else if (!inScope) {
                const bool ok = (c >= QLatin1Char('0') && c <= QLatin1Char('9'))
                    || (c >= QLatin1Char('a') && c <= QLatin1Char('f'))
                    || (c >= QLatin1Char('A') && c <= QLatin1Char('F'))
                    || c == QLatin1Char(':') || c == QLatin1Char('.');
                if (!ok) {
                    if (errorOut)
                        *errorOut = QObject::tr("Enter a valid hostname or IP address.");
                    return QString();
                }
            }
        }
    }
    return host;
}

QString normalizeSshfsUser(const QString &raw, QString *errorOut) {
    const QString user = raw.trimmed();
    if (user.isEmpty())
        return QString();
    if (user.startsWith(QLatin1Char('-'))) {
        if (errorOut)
            *errorOut = QObject::tr("Username cannot start with '-'.");
        return QString();
    }
    for (const QChar c : user) {
        if (c.isSpace() || c.unicode() < 0x20 || c.unicode() == 0x7f
            || c == QLatin1Char(':') || c == QLatin1Char('/')) {
            if (errorOut)
                *errorOut = QObject::tr("Username contains invalid characters.");
            return QString();
        }
    }
    return user;
}

QString normalizeSshfsRemotePath(const QString &raw, QString *errorOut) {
    const QString path = raw.trimmed();
    for (const QChar c : path) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f) {
            if (errorOut)
                *errorOut = QObject::tr("Remote path contains control characters.");
            return QString();
        }
    }
    return path;
}

QString normalizeSshfsMountPoint(const QString &raw, QString *errorOut) {
    QString trimmed = raw.trimmed();
    if (trimmed.isEmpty()) {
        if (errorOut)
            *errorOut = QObject::tr("Local mount point is required.");
        return QString();
    }

    const QString home = QDir::cleanPath(QDir::homePath());
    if (trimmed == QLatin1String("~"))
        trimmed = home;
    else if (trimmed.startsWith(QLatin1String("~/")))
        trimmed = home + trimmed.mid(1);

    if (!trimmed.startsWith(QLatin1Char('/'))) {
        if (errorOut)
            *errorOut = QObject::tr("Mount point must be an absolute path starting with '/' or '~/'.");
        return QString();
    }

    for (const QChar c : trimmed) {
        if (c.unicode() < 0x20 || c.unicode() == 0x7f) {
            if (errorOut)
                *errorOut = QObject::tr("Mount point cannot contain control characters.");
            return QString();
        }
    }

    const QString cleaned = QDir::cleanPath(trimmed);
    if (isProtectedMountPoint(cleaned)) {
        if (errorOut)
            *errorOut = QObject::tr("\"%1\" is a protected system directory.").arg(cleaned);
        return QString();
    }
    if (cleaned == home) {
        if (errorOut)
            *errorOut = QObject::tr("Cannot mount directly onto your home directory.");
        return QString();
    }
    return cleaned;
}

QString formatSshfsRemote(const QString &user, const QString &host, const QString &remotePath) {
    QString out;
    if (!user.isEmpty())
        out += user + QLatin1Char('@');
    if (host.contains(QLatin1Char(':')) && !host.startsWith(QLatin1Char('[')))
        out += QLatin1Char('[') + host + QLatin1Char(']');
    else
        out += host;
    out += QLatin1Char(':') + remotePath;
    return out;
}

bool parseSshfsRemote(const QString &source, QString *userOut, QString *hostOut, QString *remotePathOut) {
    const QString s = source.trimmed();
    if (s.isEmpty())
        return false;

    QString user;
    QString host;
    QString path;

    // Bracketed IPv6: [user@][ipv6]:[path]
    const qsizetype closeBracket = s.indexOf(QLatin1String("]:"));
    const qsizetype openBracket = closeBracket > 0 ? s.lastIndexOf(QLatin1Char('['), closeBracket) : -1;
    if (openBracket >= 0 && closeBracket > openBracket) {
        if (openBracket > 0) {
            if (s.at(openBracket - 1) != QLatin1Char('@'))
                return false;
            user = s.left(openBracket - 1);
        }
        host = s.mid(openBracket + 1, closeBracket - openBracket - 1);
        path = s.mid(closeBracket + 2);
    } else {
        const qsizetype colon = s.indexOf(QLatin1Char(':'));
        if (colon <= 0)
            return false;
        const QString userHost = s.left(colon);
        path = s.mid(colon + 1);
        const qsizetype at = userHost.lastIndexOf(QLatin1Char('@'));
        if (at >= 0) {
            user = userHost.left(at);
            host = userHost.mid(at + 1);
        } else {
            host = userHost;
        }
    }

    if (host.isEmpty())
        return false;
    if (userOut)
        *userOut = std::move(user);
    if (hostOut)
        *hostOut = std::move(host);
    if (remotePathOut)
        *remotePathOut = std::move(path);
    return true;
}

QString defaultSshfsName(const QString &host, const QString &remotePath, const QString &mountPoint) {
    QString path = remotePath.trimmed();
    while (path.endsWith(QLatin1Char('/')))
        path.chop(1);
    while (path.startsWith(QLatin1Char('/')))
        path.remove(0, 1);

    if (!path.isEmpty() && !host.isEmpty()) {
        const QString leaf = path.section(QLatin1Char('/'), -1);
        if (!leaf.isEmpty())
            return QObject::tr("%1 on %2").arg(leaf, host);
    }
    if (!host.isEmpty())
        return host;
    if (!mountPoint.isEmpty()) {
        const QString cleaned = QDir::cleanPath(mountPoint);
        const QString leaf = cleaned.section(QLatin1Char('/'), -1);
        if (!leaf.isEmpty())
            return leaf;
    }
    return QObject::tr("SSHFS Mount");
}

QString shortenHomePath(const QString &path) {
    const QString home = QDir::cleanPath(QDir::homePath());
    if (home.isEmpty() || home == QLatin1String("/"))
        return path;
    if (path == home)
        return QStringLiteral("~");
    if (path.startsWith(home + QLatin1Char('/')))
        return QLatin1Char('~') + path.mid(home.size());
    return path;
}

} // namespace mounts
