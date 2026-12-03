// SPDX-License-Identifier: LGPL-3.0-or-later

#include "clipboarditem.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace clipboard {

QString toJson(const QList<ClipboardItem> &items) {
    QJsonArray arr;
    for (const ClipboardItem &it : items) {
        QJsonObject obj;
        obj.insert(QStringLiteral("id"), it.id);
        obj.insert(QStringLiteral("kind"), it.kind);
        obj.insert(QStringLiteral("preview"), it.preview);
        if (!it.tooltip.isEmpty())
            obj.insert(QStringLiteral("tooltip"), it.tooltip);
        if (!it.thumbnailPath.isEmpty())
            obj.insert(QStringLiteral("thumbnailPath"), it.thumbnailPath);
        if (!it.mimeTypes.isEmpty())
            obj.insert(QStringLiteral("mimeTypes"), QJsonArray::fromStringList(it.mimeTypes));
        obj.insert(QStringLiteral("byteSize"), it.byteSize);
        obj.insert(QStringLiteral("timestamp"), it.timestamp);
        if (it.charCount > 0)
            obj.insert(QStringLiteral("charCount"), it.charCount);
        if (it.lineCount > 0)
            obj.insert(QStringLiteral("lineCount"), it.lineCount);
        if (it.fileCount > 0)
            obj.insert(QStringLiteral("fileCount"), it.fileCount);
        if (it.imageWidth > 0)
            obj.insert(QStringLiteral("imageWidth"), it.imageWidth);
        if (it.imageHeight > 0)
            obj.insert(QStringLiteral("imageHeight"), it.imageHeight);
        obj.insert(QStringLiteral("pinned"), it.pinned);
        obj.insert(QStringLiteral("active"), it.active);
        arr.append(obj);
    }
    return QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
}

QList<ClipboardItem> fromJson(const QString &json) {
    QList<ClipboardItem> out;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isArray())
        return out;

    const QJsonArray arr = doc.array();
    out.reserve(arr.size());
    for (const QJsonValue &val : arr) {
        if (!val.isObject())
            continue;
        const QJsonObject obj = val.toObject();
        ClipboardItem it;
        it.id = obj.value(QStringLiteral("id")).toString();
        it.kind = obj.value(QStringLiteral("kind")).toString();
        it.preview = obj.value(QStringLiteral("preview")).toString();
        it.tooltip = obj.value(QStringLiteral("tooltip")).toString();
        it.thumbnailPath = obj.value(QStringLiteral("thumbnailPath")).toString();
        const QJsonArray mimes = obj.value(QStringLiteral("mimeTypes")).toArray();
        for (const QJsonValue &m : mimes)
            it.mimeTypes.append(m.toString());
        it.byteSize = static_cast<qint64>(obj.value(QStringLiteral("byteSize")).toDouble());
        it.timestamp = static_cast<qint64>(obj.value(QStringLiteral("timestamp")).toDouble());
        it.charCount = obj.value(QStringLiteral("charCount")).toInt();
        it.lineCount = obj.value(QStringLiteral("lineCount")).toInt();
        it.fileCount = obj.value(QStringLiteral("fileCount")).toInt();
        it.imageWidth = obj.value(QStringLiteral("imageWidth")).toInt();
        it.imageHeight = obj.value(QStringLiteral("imageHeight")).toInt();
        it.pinned = obj.value(QStringLiteral("pinned")).toBool();
        it.active = obj.value(QStringLiteral("active")).toBool();
        out.append(std::move(it));
    }
    return out;
}

} // namespace clipboard
