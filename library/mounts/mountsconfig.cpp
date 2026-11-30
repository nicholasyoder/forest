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
        share.name = settings.value(QStringLiteral("name")).toString();
        share.uri = stripUriPassword(settings.value(QStringLiteral("uri")).toString().trimmed());
        share.mountAtLogin = settings.value(QStringLiteral("mount_at_login"), false).toBool();
        if (!share.id.isEmpty() && !share.uri.isEmpty() && !seenShareIds.contains(share.id)) {
            if (share.name.isEmpty())
                share.name = defaultShareName(share.uri);
            seenShareIds.insert(share.id);
            shares.append(std::move(share));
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

    QJsonObject root;
    root.insert(QStringLiteral("remountDrives"), drivesArr);
    root.insert(QStringLiteral("shares"), sharesArr);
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

} // namespace mounts
