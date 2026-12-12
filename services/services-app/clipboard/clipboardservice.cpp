// SPDX-License-Identifier: LGPL-3.0-or-later

#include "clipboardservice.h"
#include "forestbus.h"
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

QString blobPath(const QString &base, const QString &name) {
    return base + QStringLiteral("/blobs/") + name;
}

QString thumbPath(const QString &base, const QString &name) {
    return base + QStringLiteral("/thumbs/") + name;
}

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

void removeUnlistedFiles(const QString &dirPath, const QSet<QString> &keep) {
    QDir dir(dirPath);
    if (!dir.exists())
        return;
    for (const QString &name : dir.entryList(QDir::Files))
        if (!keep.contains(name))
            dir.remove(name);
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
    for (const QString &line : normalized.split(QLatin1Char('\n'))) {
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
    return text.size() <= kTooltipMaxChars ? text : text.left(kTooltipMaxChars) + QStringLiteral("…");
}

QStringList parseUriList(const QByteArray &raw) {
    QStringList uris;
    for (QString line : QString::fromUtf8(raw).split(QLatin1Char('\n'))) {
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
    if (!bus.registerObject(QLatin1String(forestbus::clipboard.path), this,
                            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)) {
        qCritical() << "Failed to register" << forestbus::clipboard.path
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

    for (const QJsonValue &val : doc.array()) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        Entry e;
        e.meta = clipboard::fromJsonObject(obj);
        e.meta.active = false;
        e.meta.thumbnailPath.clear();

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
        if (!e.textBlob.isEmpty() && !QFileInfo::exists(blobPath(base, e.textBlob)))
            continue;
        if (!e.imageBlob.isEmpty() && !QFileInfo::exists(blobPath(base, e.imageBlob)))
            continue;
        if (!e.htmlBlob.isEmpty() && !QFileInfo::exists(blobPath(base, e.htmlBlob)))
            e.htmlBlob.clear();
        if (!e.thumbFile.isEmpty()) {
            const QString thumbAbs = thumbPath(base, e.thumbFile);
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
        QJsonObject obj = clipboard::toJsonObject(e.meta, false);
        obj.insert(QStringLiteral("hash"), e.hash);
        auto putIfNotEmpty = [&](QLatin1String key, const QString &val) {
            if (!val.isEmpty())
                obj.insert(key, val);
        };
        putIfNotEmpty(QLatin1String("text"), e.text);
        putIfNotEmpty(QLatin1String("textBlob"), e.textBlob);
        putIfNotEmpty(QLatin1String("htmlBlob"), e.htmlBlob);
        putIfNotEmpty(QLatin1String("imageBlob"), e.imageBlob);
        putIfNotEmpty(QLatin1String("thumbFile"), e.thumbFile);
        if (!e.uriList.isEmpty())
            obj.insert(QStringLiteral("uriList"), QString::fromUtf8(e.uriList));
        putIfNotEmpty(QLatin1String("plainPaths"), e.plainPaths);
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
        for (const QString *blob : {&e.textBlob, &e.htmlBlob, &e.imageBlob})
            if (!blob->isEmpty())
                liveBlobs.insert(*blob);
        if (!e.thumbFile.isEmpty())
            liveThumbs.insert(e.thumbFile);
    }
    removeUnlistedFiles(base + QStringLiteral("/blobs"), liveBlobs);
    removeUnlistedFiles(base + QStringLiteral("/thumbs"), liveThumbs);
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
        for (const QString *blob : {&e.textBlob, &e.htmlBlob, &e.imageBlob})
            if (!blob->isEmpty())
                moveFile(blobPath(oldDir, *blob), blobPath(newDir, *blob));
        if (!e.thumbFile.isEmpty()) {
            const QString dst = thumbPath(newDir, e.thumbFile);
            moveFile(thumbPath(oldDir, e.thumbFile), dst);
            e.meta.thumbnailPath = QFileInfo::exists(dst) ? dst : QString();
        }
    }
}

void ClipboardService::deleteEntryFiles(const Entry &entry, const QString &baseDir) {
    for (const QString *blob : {&entry.textBlob, &entry.htmlBlob, &entry.imageBlob})
        if (!blob->isEmpty())
            QFile::remove(blobPath(baseDir, *blob));
    if (!entry.thumbFile.isEmpty())
        QFile::remove(thumbPath(baseDir, entry.thumbFile));
}

void ClipboardService::enforceLimit() {
    int unpinnedCount = 0;
    const QString base = activeStorageDir();
    for (int i = 0; i < m_entries.size();) {
        if (m_entries[i].meta.pinned) {
            ++i;
            continue;
        }
        if (++unpinnedCount > m_maxItems) {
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

void ClipboardService::resetActiveSelection() {
    clearActiveFlags();
    m_lastActiveId.clear();
    emit historyChanged();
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
            return QString::fromUtf8(readFileBytes(blobPath(activeStorageDir(), entry.textBlob)));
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
            : readFileBytes(blobPath(base, entry.textBlob));
        if (utf8.isEmpty())
            return payload;
        for (const char *mime : {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "STRING", "TEXT"})
            payload.insert(QLatin1String(mime), utf8);
        if (!entry.htmlBlob.isEmpty()) {
            const QByteArray html = readFileBytes(blobPath(base, entry.htmlBlob));
            if (!html.isEmpty())
                payload.insert(QStringLiteral("text/html"), html);
        }
    } else if (entry.meta.isFiles()) {
        if (entry.uriList.isEmpty())
            return payload;
        payload.insert(QStringLiteral("text/uri-list"), entry.uriList);
        const QStringList uris = parseUriList(entry.uriList);
        if (!uris.isEmpty())
            payload.insert(QStringLiteral("x-special/gnome-copied-files"),
                           ("copy\n" + uris.join(QLatin1Char('\n'))).toUtf8());
        const QByteArray plain = entry.plainPaths.isEmpty() ? entry.uriList : entry.plainPaths.toUtf8();
        for (const char *mime : {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING"})
            payload.insert(QLatin1String(mime), plain);
    } else if (entry.meta.isImage()) {
        const QByteArray png = readFileBytes(blobPath(base, entry.imageBlob));
        if (!png.isEmpty())
            payload.insert(QStringLiteral("image/png"), png);
    }
    return payload;
}

bool ClipboardService::captureFiles(const QMap<QString, QByteArray> &mimeData, Entry &entry) const {
    if (!mimeData.contains(QStringLiteral("text/uri-list")))
        return false;
    const QStringList uris = parseUriList(mimeData.value(QStringLiteral("text/uri-list")));
    if (uris.isEmpty())
        return false;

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
    entry.meta.id = entry.hash.left(16);
    return true;
}

bool ClipboardService::captureText(const QMap<QString, QByteArray> &mimeData,
                                   const QString &base, Entry &entry, bool &ignored) const {
    if (!mimeData.contains(QStringLiteral("text/plain;charset=utf-8")))
        return false;
    const QByteArray utf8 = mimeData.value(QStringLiteral("text/plain;charset=utf-8"));
    const QString text = QString::fromUtf8(utf8);
    if (text.isEmpty() || (m_ignoreWhitespace && text.trimmed().isEmpty())) {
        ignored = true;
        return false;
    }

    entry.meta.kind = QStringLiteral("text");
    entry.meta.byteSize = utf8.size();
    entry.meta.charCount = text.size();
    entry.meta.lineCount = text.count(QLatin1Char('\n')) + 1;
    entry.meta.preview = buildTextPreview(text);
    entry.meta.tooltip = buildTextTooltip(text);
    entry.hash = sha256Hex("text:", utf8);
    entry.meta.id = entry.hash.left(16);

    if (utf8.size() <= kInlineTextLimit) {
        entry.text = text;
    } else {
        entry.textBlob = entry.meta.id + QStringLiteral(".txt");
        if (!writePrivateFile(blobPath(base, entry.textBlob), utf8))
            return false;
    }
    if (mimeData.contains(QStringLiteral("text/html"))) {
        const QByteArray html = mimeData.value(QStringLiteral("text/html"));
        if (!html.isEmpty()) {
            entry.htmlBlob = entry.meta.id + QStringLiteral(".html");
            if (!writePrivateFile(blobPath(base, entry.htmlBlob), html))
                entry.htmlBlob.clear();
        }
    }
    return true;
}

bool ClipboardService::captureImage(const QMap<QString, QByteArray> &mimeData,
                                    const QString &base, Entry &entry) const {
    if (!m_storeImages)
        return false;
    QByteArray rawImage;
    QString imageMime;
    for (auto it = mimeData.cbegin(); it != mimeData.cend(); ++it) {
        if (it.key().startsWith(QStringLiteral("image/"))) {
            imageMime = it.key();
            rawImage = it.value();
            break;
        }
    }
    if (rawImage.isEmpty())
        return false;

    const QImage img = QImage::fromData(rawImage);
    if (img.isNull())
        return false;

    QByteArray pngBytes;
    if (imageMime == QLatin1String("image/png")) {
        pngBytes = std::move(rawImage);
    } else {
        QBuffer buf(&pngBytes);
        buf.open(QIODevice::WriteOnly);
        if (!img.save(&buf, "PNG"))
            return false;
    }

    entry.meta.kind = QStringLiteral("image");
    entry.meta.imageWidth = img.width();
    entry.meta.imageHeight = img.height();
    entry.meta.byteSize = pngBytes.size();
    entry.meta.preview = QStringLiteral("Image (%1×%2)").arg(img.width()).arg(img.height());
    entry.hash = sha256Hex("image:", pngBytes);
    entry.meta.id = entry.hash.left(16);

    entry.imageBlob = entry.meta.id + QStringLiteral(".png");
    if (!writePrivateFile(blobPath(base, entry.imageBlob), pngBytes))
        return false;

    const QImage thumb = img.scaled(kThumbMaxW, kThumbMaxH, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QByteArray thumbBytes;
    QBuffer thumbBuf(&thumbBytes);
    thumbBuf.open(QIODevice::WriteOnly);
    if (thumb.save(&thumbBuf, "PNG")) {
        entry.thumbFile = entry.meta.id + QStringLiteral(".png");
        const QString thumbAbs = thumbPath(base, entry.thumbFile);
        if (writePrivateFile(thumbAbs, thumbBytes))
            entry.meta.thumbnailPath = thumbAbs;
        else
            entry.thumbFile.clear();
    }
    return true;
}

void ClipboardService::onAvailabilityChanged(bool available) {
    emit availabilityChanged(available);
}

void ClipboardService::onExternalSelectionStarted() {
    m_restoreTimer.stop();
}

void ClipboardService::onSelectionCaptured(const QMap<QString, QByteArray> &mimeData) {
    m_restoreTimer.stop();
    m_lastWasSecret = false;
    if (m_paused) {
        resetActiveSelection();
        return;
    }

    const QString base = activeStorageDir();
    Entry entry;
    entry.meta.timestamp = QDateTime::currentMSecsSinceEpoch();

    bool ignored = false;
    bool captured = captureFiles(mimeData, entry);
    if (!captured)
        captured = captureText(mimeData, base, entry, ignored);
    if (ignored) {
        resetActiveSelection();
        return;
    }
    if (!captured)
        captured = captureImage(mimeData, base, entry);
    if (!captured)
        return;

    clearActiveFlags();
    const int existing = findIndexByHash(entry.hash);
    if (existing >= 0) {
        entry.meta.pinned = m_entries[existing].meta.pinned;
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
    resetActiveSelection();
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
    resetActiveSelection();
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

void ClipboardService::clearEntries(bool includePinned) {
    m_restoreTimer.stop();
    const QString base = activeStorageDir();
    bool removedActive = false;
    for (int i = m_entries.size() - 1; i >= 0; --i) {
        if (!includePinned && m_entries[i].meta.pinned)
            continue;
        if (m_entries[i].meta.id == m_lastActiveId)
            removedActive = true;
        deleteEntryFiles(m_entries[i], base);
        m_entries.removeAt(i);
    }

    if (includePinned || removedActive || m_lastActiveId.isEmpty()) {
        m_lastActiveId.clear();
        m_lastWasSecret = false;
        clearActiveFlags();
        if (m_client)
            m_client->clearSelection();
    }

    saveHistory();
    emit historyChanged();
}

void ClipboardService::clear() {
    clearEntries(false);
}

void ClipboardService::clearAll() {
    clearEntries(true);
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
    }

    if (m_client)
        m_client->setLimits(static_cast<qint64>(m_maxItemSizeMb) * 1024 * 1024, m_storeImages);

    enforceLimit();
    saveHistory();
    emit historyChanged();
}
