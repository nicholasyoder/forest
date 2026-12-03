// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CLIPBOARDITEM_H
#define CLIPBOARDITEM_H

#include "clipboardconfig.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace clipboard {

struct ClipboardItem {
    QString id;
    QString kind;          // "text", "image", "files"
    QString preview;       // display text / filename summary
    QString tooltip;       // fuller text or file list for hover tooltips
    QString thumbnailPath; // cached PNG thumbnail on disk for image entries
    QStringList mimeTypes;
    qint64 byteSize = 0;
    qint64 timestamp = 0;  // ms since epoch
    int charCount = 0;
    int lineCount = 0;
    int fileCount = 0;
    int imageWidth = 0;
    int imageHeight = 0;
    bool pinned = false;
    bool active = false;

    bool isText() const { return kind == QLatin1String("text"); }
    bool isImage() const { return kind == QLatin1String("image"); }
    bool isFiles() const { return kind == QLatin1String("files"); }
};

QString toJson(const QList<ClipboardItem> &items);
QList<ClipboardItem> fromJson(const QString &json);

} // namespace clipboard

#endif // CLIPBOARDITEM_H
