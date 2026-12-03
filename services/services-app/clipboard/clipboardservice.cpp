// SPDX-License-Identifier: LGPL-3.0-or-later

#include "clipboardservice.h"
#include "datacontrolclient.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusError>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <QUrl>

#include <unistd.h>

namespace {

constexpr qsizetype kInlineTextLimit = 64 * 1024;
constexpr int kPreviewMaxChars = 300;
constexpr int kTooltipMaxChars = 1200;
constexpr int kThumbMaxW = 160;
constexpr int kThumbMaxH = 88;
// Toolkits often destroy their old wl_data_source before setting the replacement; wait briefly
// before reclaiming NULL selections so we don't overwrite the replacement.
constexpr int kRestoreDelayMs = 80;
constexpr QFileDevice::Permissions kDirPerms =
    QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner;
constexpr QFileDevice::Permissions kFilePerms =
    QFileDevice::ReadOwner | QFileDevice::WriteOwner;

bool ensurePrivateDir(const QString &path) {
    QDir dir(path);
    if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
        return false;
    QFile::setPermissions(path, kDirPerms);
    return true;
}

bool writePrivateFile(const QString &path, const QByteArray &data) {
    ensurePrivateDir(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.setPermissions(kFilePerms);
    if (file.write(data) != data.size()) {
        file.cancelWriting();
        return false;
    }
    if (!file.commit())
        return false;
    QFile::setPermissions(path, kFilePerms);
    return true;
}

QByteArray readFileBytes(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

QString sha256Hex(const QByteArray &prefix, const QByteArray &payload) {
    QCryptographicHash h(QCryptographicHash::Sha256);
    h.addData(prefix);
    h.addData(payload);
    return QString::fromLatin1(h.result().toHex());
}

QString buildTextPreview(const QString &text) {
    QString normalized = text;
    normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    QStringList lines;
    const QStringList rawLines = normalized.split(QLatin1Char('\n'));
    for (const QString &line : rawLines) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty())
            continue;
        lines.append(trimmed);
        if (lines.size() == 2)
            break;
    }
    QString out = lines.isEmpty() ? normalized.trimmed() : lines.join(QLatin1Char('\n'));
    if (out.size() > kPreviewMaxChars)
        out = out.left(kPreviewMaxChars) + QStringLiteral("…");
    return out;
}

QString buildTextTooltip(const QString &text) {
    if (text.size() <= kTooltipMaxChars)
        return text;
    return text.left(kTooltipMaxChars) + QStringLiteral("…");
}

QStringList parseUriList(const QByteArray &raw) {
    QStringList uris;
    const QString text = QString::fromUtf8(raw);
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        const QUrl url(line);
        if (url.isValid() && !url.scheme().isEmpty())
            uris.append(line);
    }
    return uris;
}

} // namespace

ClipboardService::ClipboardService(QObject *parent) : QObject(parent) {
    m_restoreTimer.setSingleShot(true);
    m_restoreTimer.setInterval(kRestoreDelayMs);
    connect(&m_restoreTimer, &QTimer::timeout, this, &ClipboardService::onRestoreTimeout);
}

ClipboardService::~ClipboardService() {
    if (m_client) {
        m_client->stop();
        delete m_client;
        m_client = nullptr;
    }
    if (!m_saveHistory)
        QDir(runtimeStorageDir()).removeRecursively();
}

void ClipboardService::setup() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QLatin1String(clipboardconfig::dbus_path), this,
                            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)) {
        qCritical() << "Failed to register" << clipboardconfig::dbus_path
                    << "on DBus:" << bus.lastError().message();
    }

    loadSettings();
    if (m_saveHistory)
        loadHistory();

    m_client = new DataControlClient(this);
    m_client->setLimits(static_cast<qint64>(m_maxItemSizeMb) * 1024 * 1024, m_storeImages);
    connect(m_client, &DataControlClient::availabilityChanged,
            this, &ClipboardService::onAvailabilityChanged);
    connect(m_client, &DataControlClient::externalSelectionStarted,
            this, &ClipboardService::onExternalSelectionStarted);
    connect(m_client, &DataControlClient::selectionCaptured,
            this, &ClipboardService::onSelectionCaptured);
    connect(m_client, &DataControlClient::secretSelectionObserved,
            this, &ClipboardService::onSecretSelectionObserved);
    connect(m_client, &DataControlClient::selectionCleared,
            this, &ClipboardService::onSelectionCleared);
    m_client->start();
}

bool ClipboardService::isAvailable() const {
    return m_client && m_client->isAvailable();
}

QString ClipboardService::persistentStorageDir() {
    const QString dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return QDir::cleanPath(dataHome) + QStringLiteral("/forest/clipboard");
}

QString ClipboardService::runtimeStorageDir() {
    QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty())
        runtime = QStringLiteral("/tmp/forest-runtime-%1").arg(::getuid());
    return QDir::cleanPath(runtime) + QStringLiteral("/forest/clipboard");
}

QString ClipboardService::activeStorageDir() const {
    return m_saveHistory ? persistentStorageDir() : runtimeStorageDir();
}

void ClipboardService::loadSettings() {
    QSettings settings(QStringLiteral("Forest"), QLatin1String(clipboardconfig::settings_app));
    settings.sync();
    m_maxItems = qBound(clipboardconfig::max_items_min,
                        settings.value(QLatin1String(clipboardconfig::max_items),
                                       clipboardconfig::max_items_default).toInt(),
                        clipboardconfig::max_items_max);
    m_persistOnExit = settings.value(QLatin1String(clipboardconfig::persist_on_exit),
                                     clipboardconfig::persist_on_exit_default).toBool();
    m_saveHistory = settings.value(QLatin1String(clipboardconfig::save_history),
                                   clipboardconfig::save_history_default).toBool();
    m_storeImages = settings.value(QLatin1String(clipboardconfig::store_images),
                                   clipboardconfig::store_images_default).toBool();
    m_maxItemSizeMb = qBound(clipboardconfig::max_item_size_mb_min,
                             settings.value(QLatin1String(clipboardconfig::max_item_size_mb),
                                            clipboardconfig::max_item_size_mb_default).toInt(),
                             clipboardconfig::max_item_size_mb_max);
    m_ignoreWhitespace = settings.value(QLatin1String(clipboardconfig::ignore_whitespace),
                                        clipboardconfig::ignore_whitespace_default).toBool();
}

void ClipboardService::loadHistory() {
    m_entries.clear();
    const QString base = persistentStorageDir();
    const QByteArray raw = readFileBytes(base + QStringLiteral("/history.json"));
    if (raw.isEmpty())
        return;

    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isArray())
        return;

    const QJsonArray arr = doc.array();
    for (const QJsonValue &val : arr) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        Entry e;
        e.meta.id = obj.value(QStringLiteral("id")).toString();
        e.meta.kind = obj.value(QStringLiteral("kind")).toString();
        e.meta.preview = obj.value(QStringLiteral("preview")).toString();
        e.meta.tooltip = obj.value(QStringLiteral("tooltip")).toString();
        e.meta.byteSize = static_cast<qint64>(obj.value(QStringLiteral("byteSize")).toDouble());
        e.meta.timestamp = static_cast<qint64>(obj.value(QStringLiteral("timestamp")).toDouble());
        e.meta.charCount = obj.value(QStringLiteral("charCount")).toInt();
        e.meta.lineCount = obj.value(QStringLiteral("lineCount")).toInt();
        e.meta.fileCount = obj.value(QStringLiteral("fileCount")).toInt();
        e.meta.imageWidth = obj.value(QStringLiteral("imageWidth")).toInt();
        e.meta.imageHeight = obj.value(QStringLiteral("imageHeight")).toInt();
        e.meta.pinned = obj.value(QStringLiteral("pinned")).toBool();
        e.meta.active = false;
        const QJsonArray mimes = obj.value(QStringLiteral("mimeTypes")).toArray();
        for (const QJsonValue &m : mimes)
            e.meta.mimeTypes.append(m.toString());

        e.hash = obj.value(QStringLiteral("hash")).toString();
        e.text = obj.value(QStringLiteral("text")).toString();
        e.textBlob = obj.value(QStringLiteral("textBlob")).toString();
        e.htmlBlob = obj.value(QStringLiteral("htmlBlob")).toString();
        e.imageBlob = obj.value(QStringLiteral("imageBlob")).toString();
        e.thumbFile = obj.value(QStringLiteral("thumbFile")).toString();
        e.uriList = obj.value(QStringLiteral("uriList")).toString().toUtf8();
        e.plainPaths = obj.value(QStringLiteral("plainPaths")).toString();

        if (e.meta.id.isEmpty() || e.hash.isEmpty())
            continue;
        if (!e.textBlob.isEmpty() && !QFileInfo::exists(base + QStringLiteral("/blobs/") + e.textBlob))
            continue;
        if (!e.imageBlob.isEmpty() && !QFileInfo::exists(base + QStringLiteral("/blobs/") + e.imageBlob))
            continue;
        if (!e.htmlBlob.isEmpty() && !QFileInfo::exists(base + QStringLiteral("/blobs/") + e.htmlBlob))
            e.htmlBlob.clear();
        if (!e.thumbFile.isEmpty()) {
            const QString thumbAbs = base + QStringLiteral("/thumbs/") + e.thumbFile;
            if (QFileInfo::exists(thumbAbs))
                e.meta.thumbnailPath = thumbAbs;
            else
                e.thumbFile.clear();
        }
        m_entries.append(std::move(e));
    }

    enforceLimit();
    pruneOrphanFiles();
}

void ClipboardService::saveHistory() {
    if (!m_saveHistory)
        return;

    const QString base = persistentStorageDir();
    ensurePrivateDir(base);

    QJsonArray arr;
    for (const Entry &e : std::as_const(m_entries)) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), e.meta.id);
        obj.insert(QStringLiteral("kind"), e.meta.kind);
        obj.insert(QStringLiteral("preview"), e.meta.preview);
        if (!e.meta.tooltip.isEmpty())
            obj.insert(QStringLiteral("tooltip"), e.meta.tooltip);
        obj.insert(QStringLiteral("byteSize"), e.meta.byteSize);
        obj.insert(QStringLiteral("timestamp"), e.meta.timestamp);
        if (e.meta.charCount > 0)
            obj.insert(QStringLiteral("charCount"), e.meta.charCount);
        if (e.meta.lineCount > 0)
            obj.insert(QStringLiteral("lineCount"), e.meta.lineCount);
        if (e.meta.fileCount > 0)
            obj.insert(QStringLiteral("fileCount"), e.meta.fileCount);
        if (e.meta.imageWidth > 0)
            obj.insert(QStringLiteral("imageWidth"), e.meta.imageWidth);
        if (e.meta.imageHeight > 0)
            obj.insert(QStringLiteral("imageHeight"), e.meta.imageHeight);
        obj.insert(QStringLiteral("pinned"), e.meta.pinned);
        if (!e.meta.mimeTypes.isEmpty())
            obj.insert(QStringLiteral("mimeTypes"), QJsonArray::fromStringList(e.meta.mimeTypes));

        obj.insert(QStringLiteral("hash"), e.hash);
        if (!e.text.isEmpty())
            obj.insert(QStringLiteral("text"), e.text);
        if (!e.textBlob.isEmpty())
            obj.insert(QStringLiteral("textBlob"), e.textBlob);
        if (!e.htmlBlob.isEmpty())
            obj.insert(QStringLiteral("htmlBlob"), e.htmlBlob);
        if (!e.imageBlob.isEmpty())
            obj.insert(QStringLiteral("imageBlob"), e.imageBlob);
        if (!e.thumbFile.isEmpty())
            obj.insert(QStringLiteral("thumbFile"), e.thumbFile);
        if (!e.uriList.isEmpty())
            obj.insert(QStringLiteral("uriList"), QString::fromUtf8(e.uriList));
        if (!e.plainPaths.isEmpty())
            obj.insert(QStringLiteral("plainPaths"), e.plainPaths);
        arr.append(obj);
    }

    writePrivateFile(base + QStringLiteral("/history.json"),
                     QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

void ClipboardService::pruneOrphanFiles() {
    const QString base = activeStorageDir();
    QSet<QString> liveBlobs;
    QSet<QString> liveThumbs;
    for (const Entry &e : std::as_const(m_entries)) {
        if (!e.textBlob.isEmpty()) liveBlobs.insert(e.textBlob);
        if (!e.htmlBlob.isEmpty()) liveBlobs.insert(e.htmlBlob);
        if (!e.imageBlob.isEmpty()) liveBlobs.insert(e.imageBlob);
        if (!e.thumbFile.isEmpty()) liveThumbs.insert(e.thumbFile);
    }

    QDir blobDir(base + QStringLiteral("/blobs"));
    if (blobDir.exists()) {
        for (const QString &name : blobDir.entryList(QDir::Files))
            if (!liveBlobs.contains(name))
                blobDir.remove(name);
    }
    QDir thumbDir(base + QStringLiteral("/thumbs"));
    if (thumbDir.exists()) {
        for (const QString &name : thumbDir.entryList(QDir::Files))
            if (!liveThumbs.contains(name))
                thumbDir.remove(name);
    }
}

void ClipboardService::migrateStorageDir(const QString &oldDir, const QString &newDir) {
    if (oldDir == newDir)
        return;

    auto moveFile = [](const QString &src, const QString &dst) {
        if (!QFileInfo::exists(src))
            return;
        ensurePrivateDir(QFileInfo(dst).absolutePath());
        QFile::remove(dst);
        if (!QFile::rename(src, dst)) {
            const QByteArray bytes = readFileBytes(src);
            if (!bytes.isEmpty())
                writePrivateFile(dst, bytes);
            QFile::remove(src);
        } else {
            QFile::setPermissions(dst, kFilePerms);
        }
    };

    for (Entry &e : m_entries) {
        if (!e.textBlob.isEmpty())
            moveFile(oldDir + QStringLiteral("/blobs/") + e.textBlob,
                     newDir + QStringLiteral("/blobs/") + e.textBlob);
        if (!e.htmlBlob.isEmpty())
            moveFile(oldDir + QStringLiteral("/blobs/") + e.htmlBlob,
                     newDir + QStringLiteral("/blobs/") + e.htmlBlob);
        if (!e.imageBlob.isEmpty())
            moveFile(oldDir + QStringLiteral("/blobs/") + e.imageBlob,
                     newDir + QStringLiteral("/blobs/") + e.imageBlob);
        if (!e.thumbFile.isEmpty()) {
            const QString dst = newDir + QStringLiteral("/thumbs/") + e.thumbFile;
            moveFile(oldDir + QStringLiteral("/thumbs/") + e.thumbFile, dst);
            e.meta.thumbnailPath = QFileInfo::exists(dst) ? dst : QString();
        }
    }
}

void ClipboardService::deleteEntryFiles(const Entry &entry, const QString &baseDir) {
    if (!entry.textBlob.isEmpty())
        QFile::remove(baseDir + QStringLiteral("/blobs/") + entry.textBlob);
    if (!entry.htmlBlob.isEmpty())
        QFile::remove(baseDir + QStringLiteral("/blobs/") + entry.htmlBlob);
    if (!entry.imageBlob.isEmpty())
        QFile::remove(baseDir + QStringLiteral("/blobs/") + entry.imageBlob);
    if (!entry.thumbFile.isEmpty())
        QFile::remove(baseDir + QStringLiteral("/thumbs/") + entry.thumbFile);
}

void ClipboardService::enforceLimit() {
    int unpinnedCount = 0;
    const QString base = activeStorageDir();
    for (int i = 0; i < m_entries.size();) {
        if (m_entries[i].meta.pinned) {
            ++i;
            continue;
        }
        ++unpinnedCount;
        if (unpinnedCount > m_maxItems) {
            if (m_entries[i].meta.id == m_lastActiveId)
                m_lastActiveId.clear();
            deleteEntryFiles(m_entries[i], base);
            m_entries.removeAt(i);
        } else {
            ++i;
        }
    }
}

void ClipboardService::clearActiveFlags() {
    for (Entry &e : m_entries)
        e.meta.active = false;
}

int ClipboardService::findIndexById(const QString &id) const {
    for (int i = 0; i < m_entries.size(); ++i)
        if (m_entries[i].meta.id == id)
            return i;
    return -1;
}

int ClipboardService::findIndexByHash(const QString &hash) const {
    for (int i = 0; i < m_entries.size(); ++i)
        if (m_entries[i].hash == hash)
            return i;
    return -1;
}

QString ClipboardService::entryFullText(const Entry &entry) const {
    if (entry.meta.isText()) {
        if (!entry.textBlob.isEmpty())
            return QString::fromUtf8(readFileBytes(activeStorageDir() + QStringLiteral("/blobs/") + entry.textBlob));
        return entry.text;
    }
    if (entry.meta.isFiles())
        return entry.plainPaths + QLatin1Char('\n') + entry.meta.preview;
    return entry.meta.preview;
}

QMap<QString, QByteArray> ClipboardService::buildSelectionPayload(const Entry &entry) const {
    QMap<QString, QByteArray> payload;
    const QString base = activeStorageDir();

    if (entry.meta.isText()) {
        const QByteArray utf8 = entry.textBlob.isEmpty()
            ? entry.text.toUtf8()
            : readFileBytes(base + QStringLiteral("/blobs/") + entry.textBlob);
        if (utf8.isEmpty())
            return payload;
        payload.insert(QStringLiteral("text/plain;charset=utf-8"), utf8);
        payload.insert(QStringLiteral("text/plain"), utf8);
        payload.insert(QStringLiteral("UTF8_STRING"), utf8);
        payload.insert(QStringLiteral("STRING"), utf8);
        payload.insert(QStringLiteral("TEXT"), utf8);
        if (!entry.htmlBlob.isEmpty()) {
            const QByteArray html = readFileBytes(base + QStringLiteral("/blobs/") + entry.htmlBlob);
            if (!html.isEmpty())
                payload.insert(QStringLiteral("text/html"), html);
        }
    } else if (entry.meta.isFiles()) {
        if (entry.uriList.isEmpty())
            return payload;
        payload.insert(QStringLiteral("text/uri-list"), entry.uriList);
        const QStringList uris = parseUriList(entry.uriList);
        if (!uris.isEmpty()) {
            const QByteArray gnome = ("copy\n" + uris.join(QLatin1Char('\n'))).toUtf8();
            payload.insert(QStringLiteral("x-special/gnome-copied-files"), gnome);
        }
        const QByteArray plain = entry.plainPaths.isEmpty() ? entry.uriList : entry.plainPaths.toUtf8();
        payload.insert(QStringLiteral("text/plain;charset=utf-8"), plain);
        payload.insert(QStringLiteral("text/plain"), plain);
        payload.insert(QStringLiteral("UTF8_STRING"), plain);
    } else if (entry.meta.isImage()) {
        const QByteArray png = readFileBytes(base + QStringLiteral("/blobs/") + entry.imageBlob);
        if (!png.isEmpty())
            payload.insert(QStringLiteral("image/png"), png);
    }
    return payload;
}

void ClipboardService::onAvailabilityChanged(bool) {
    emit historyChanged();
}

void ClipboardService::onExternalSelectionStarted() {
    m_restoreTimer.stop();
}

void ClipboardService::onSelectionCaptured(const QMap<QString, QByteArray> &mimeData) {
    m_restoreTimer.stop();
    m_lastWasSecret = false;
    if (m_paused) {
        clearActiveFlags();
        m_lastActiveId.clear();
        emit historyChanged();
        return;
    }

    const QString base = activeStorageDir();
    Entry entry;
    entry.meta.timestamp = QDateTime::currentMSecsSinceEpoch();

    if (mimeData.contains(QStringLiteral("text/uri-list"))) {
        const QByteArray rawUris = mimeData.value(QStringLiteral("text/uri-list"));
        const QStringList uris = parseUriList(rawUris);
        if (!uris.isEmpty()) {
            const QByteArray normalized = (uris.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n")).toUtf8();
            QStringList displayNames;
            QStringList paths;
            for (const QString &u : uris) {
                const QUrl url(u);
                const QString local = url.isLocalFile() ? url.toLocalFile() : u;
                paths.append(local);
                const QString fname = url.isLocalFile() ? QFileInfo(local).fileName() : url.fileName();
                displayNames.append(fname.isEmpty() ? local : fname);
            }
            entry.meta.kind = QStringLiteral("files");
            entry.meta.fileCount = uris.size();
            entry.meta.byteSize = normalized.size();
            entry.meta.mimeTypes = {QStringLiteral("text/uri-list")};
            entry.meta.preview = uris.size() == 1
                ? displayNames.first()
                : QStringLiteral("%1 (+%2 more)").arg(displayNames.first()).arg(uris.size() - 1);
            entry.meta.tooltip = paths.mid(0, 20).join(QLatin1Char('\n'));
            if (paths.size() > 20)
                entry.meta.tooltip += QStringLiteral("\n…");
            entry.uriList = normalized;
            entry.plainPaths = mimeData.contains(QStringLiteral("text/plain;charset=utf-8"))
                ? QString::fromUtf8(mimeData.value(QStringLiteral("text/plain;charset=utf-8")))
                : paths.join(QLatin1Char('\n'));
            entry.hash = sha256Hex("files:", normalized);
        }
    }

    if (entry.hash.isEmpty() && mimeData.contains(QStringLiteral("text/plain;charset=utf-8"))) {
        const QByteArray utf8 = mimeData.value(QStringLiteral("text/plain;charset=utf-8"));
        const QString text = QString::fromUtf8(utf8);
        if (text.isEmpty() || (m_ignoreWhitespace && text.trimmed().isEmpty())) {
            clearActiveFlags();
            m_lastActiveId.clear();
            emit historyChanged();
            return;
        }
        entry.meta.kind = QStringLiteral("text");
        entry.meta.byteSize = utf8.size();
        entry.meta.charCount = text.size();
        entry.meta.lineCount = text.count(QLatin1Char('\n')) + 1;
        entry.meta.preview = buildTextPreview(text);
        entry.meta.tooltip = buildTextTooltip(text);
        entry.meta.mimeTypes = {QStringLiteral("text/plain")};
        if (mimeData.contains(QStringLiteral("text/html")))
            entry.meta.mimeTypes.append(QStringLiteral("text/html"));
        entry.hash = sha256Hex("text:", utf8);
        entry.meta.id = entry.hash.left(16);

        if (utf8.size() <= kInlineTextLimit) {
            entry.text = text;
        } else {
            entry.textBlob = entry.meta.id + QStringLiteral(".txt");
            if (!writePrivateFile(base + QStringLiteral("/blobs/") + entry.textBlob, utf8))
                return;
        }
        if (mimeData.contains(QStringLiteral("text/html"))) {
            const QByteArray html = mimeData.value(QStringLiteral("text/html"));
            if (!html.isEmpty()) {
                entry.htmlBlob = entry.meta.id + QStringLiteral(".html");
                if (!writePrivateFile(base + QStringLiteral("/blobs/") + entry.htmlBlob, html))
                    entry.htmlBlob.clear();
            }
        }
    }

    if (entry.hash.isEmpty() && m_storeImages) {
        QByteArray rawImage;
        QString imageMime;
        for (auto it = mimeData.cbegin(); it != mimeData.cend(); ++it) {
            if (it.key().startsWith(QStringLiteral("image/"))) {
                imageMime = it.key();
                rawImage = it.value();
                break;
            }
        }
        if (!rawImage.isEmpty()) {
            const QImage img = QImage::fromData(rawImage);
            if (img.isNull())
                return;

            QByteArray pngBytes;
            if (imageMime == QLatin1String("image/png")) {
                pngBytes = rawImage;
            } else {
                QBuffer buf(&pngBytes);
                buf.open(QIODevice::WriteOnly);
                if (!img.save(&buf, "PNG"))
                    return;
            }

            entry.meta.kind = QStringLiteral("image");
            entry.meta.imageWidth = img.width();
            entry.meta.imageHeight = img.height();
            entry.meta.byteSize = pngBytes.size();
            entry.meta.mimeTypes = {QStringLiteral("image/png")};
            entry.meta.preview = QStringLiteral("Image (%1×%2)").arg(img.width()).arg(img.height());
            entry.hash = sha256Hex("image:", pngBytes);
            entry.meta.id = entry.hash.left(16);

            entry.imageBlob = entry.meta.id + QStringLiteral(".png");
            if (!writePrivateFile(base + QStringLiteral("/blobs/") + entry.imageBlob, pngBytes))
                return;

            const QImage thumb = img.scaled(kThumbMaxW, kThumbMaxH, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            QByteArray thumbBytes;
            QBuffer thumbBuf(&thumbBytes);
            thumbBuf.open(QIODevice::WriteOnly);
            if (thumb.save(&thumbBuf, "PNG")) {
                entry.thumbFile = entry.meta.id + QStringLiteral(".png");
                const QString thumbAbs = base + QStringLiteral("/thumbs/") + entry.thumbFile;
                if (writePrivateFile(thumbAbs, thumbBytes))
                    entry.meta.thumbnailPath = thumbAbs;
                else
                    entry.thumbFile.clear();
            }
        }
    }

    if (entry.hash.isEmpty())
        return;

    if (entry.meta.id.isEmpty())
        entry.meta.id = entry.hash.left(16);

    clearActiveFlags();
    const int existing = findIndexByHash(entry.hash);
    if (existing >= 0) {
        entry.meta.pinned = m_entries[existing].meta.pinned;
        // Preserve existing html/blobs if this entry already owned the same filenames; delete any replaced files.
        if (!m_entries[existing].htmlBlob.isEmpty() && entry.htmlBlob.isEmpty())
            entry.htmlBlob = m_entries[existing].htmlBlob;
        m_entries.removeAt(existing);
    }

    entry.meta.active = true;
    m_lastActiveId = entry.meta.id;
    m_entries.prepend(std::move(entry));

    enforceLimit();
    saveHistory();
    emit historyChanged();
}

void ClipboardService::onSecretSelectionObserved() {
    m_restoreTimer.stop();
    m_lastWasSecret = true;
    m_lastActiveId.clear();
    clearActiveFlags();
    emit historyChanged();
}

void ClipboardService::onSelectionCleared(quint64 selectionSeq) {
    m_pendingRestoreSeq = selectionSeq;
    m_restoreTimer.start();
}

void ClipboardService::onRestoreTimeout() {
    if (m_persistOnExit && !m_lastWasSecret && !m_paused && !m_lastActiveId.isEmpty()) {
        const int idx = findIndexById(m_lastActiveId);
        if (idx >= 0) {
            const QMap<QString, QByteArray> payload = buildSelectionPayload(m_entries[idx]);
            if (!payload.isEmpty() && m_client) {
                m_client->restoreSelection(payload, m_pendingRestoreSeq);
                return;
            }
        }
    }

    m_lastWasSecret = false;
    m_lastActiveId.clear();
    clearActiveFlags();
    emit historyChanged();
}

QString ClipboardService::listItems() const {
    QList<clipboard::ClipboardItem> out;
    out.reserve(m_entries.size());
    for (const Entry &e : m_entries)
        out.append(e.meta);
    return clipboard::toJson(out);
}

QString ClipboardService::searchItems(const QString &query) const {
    const QStringList words = query.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (words.isEmpty())
        return listItems();

    QList<clipboard::ClipboardItem> out;
    for (const Entry &e : m_entries) {
        const QString haystack = (entryFullText(e) + QLatin1Char('\n') + e.meta.kind).toLower();
        bool match = true;
        for (const QString &w : words) {
            if (!haystack.contains(w)) {
                match = false;
                break;
            }
        }
        if (match)
            out.append(e.meta);
    }
    return clipboard::toJson(out);
}

void ClipboardService::selectItem(const QString &id) {
    m_restoreTimer.stop();
    const int idx = findIndexById(id);
    if (idx < 0)
        return;

    const QMap<QString, QByteArray> payload = buildSelectionPayload(m_entries[idx]);
    if (payload.isEmpty())
        return;

    Entry chosen = std::move(m_entries[idx]);
    m_entries.removeAt(idx);
    clearActiveFlags();
    chosen.meta.timestamp = QDateTime::currentMSecsSinceEpoch();
    chosen.meta.active = true;
    m_lastActiveId = chosen.meta.id;
    m_lastWasSecret = false;
    m_entries.prepend(std::move(chosen));

    if (m_client)
        m_client->setSelection(payload);

    saveHistory();
    emit historyChanged();
}

void ClipboardService::removeItem(const QString &id) {
    m_restoreTimer.stop();
    const int idx = findIndexById(id);
    if (idx < 0)
        return;

    const bool wasActive = (m_entries[idx].meta.id == m_lastActiveId);
    deleteEntryFiles(m_entries[idx], activeStorageDir());
    m_entries.removeAt(idx);

    if (wasActive) {
        m_lastActiveId.clear();
        m_lastWasSecret = false;
        if (m_client)
            m_client->clearSelection();
    }

    saveHistory();
    emit historyChanged();
}

void ClipboardService::setPinned(const QString &id, bool pinned) {
    const int idx = findIndexById(id);
    if (idx < 0 || m_entries[idx].meta.pinned == pinned)
        return;

    m_entries[idx].meta.pinned = pinned;
    if (!pinned)
        enforceLimit();

    saveHistory();
    emit historyChanged();
}

void ClipboardService::clear() {
    m_restoreTimer.stop();
    const QString base = activeStorageDir();
    bool removedActive = false;
    for (int i = m_entries.size() - 1; i >= 0; --i) {
        if (m_entries[i].meta.pinned)
            continue;
        if (m_entries[i].meta.id == m_lastActiveId)
            removedActive = true;
        deleteEntryFiles(m_entries[i], base);
        m_entries.removeAt(i);
    }

    if (removedActive || m_lastActiveId.isEmpty()) {
        m_lastActiveId.clear();
        m_lastWasSecret = false;
        clearActiveFlags();
        if (m_client)
            m_client->clearSelection();
    }

    saveHistory();
    emit historyChanged();
}

void ClipboardService::clearAll() {
    m_restoreTimer.stop();
    const QString base = activeStorageDir();
    for (const Entry &e : std::as_const(m_entries))
        deleteEntryFiles(e, base);
    m_entries.clear();
    m_lastActiveId.clear();
    m_lastWasSecret = false;
    if (m_client)
        m_client->clearSelection();

    saveHistory();
    emit historyChanged();
}

void ClipboardService::setPaused(bool paused) {
    if (m_paused == paused)
        return;
    m_paused = paused;
    emit pausedChanged(m_paused);
}

void ClipboardService::reloadSettings() {
    const bool wasSaving = m_saveHistory;
    const QString oldDir = activeStorageDir();

    loadSettings();

    const QString newDir = activeStorageDir();
    if (wasSaving != m_saveHistory) {
        migrateStorageDir(oldDir, newDir);
        if (!m_saveHistory)
            QDir(persistentStorageDir()).removeRecursively();
        else
            saveHistory();
    }

    if (m_client)
        m_client->setLimits(static_cast<qint64>(m_maxItemSizeMb) * 1024 * 1024, m_storeImages);

    enforceLimit();
    saveHistory();
    emit historyChanged();
}
