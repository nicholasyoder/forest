// SPDX-License-Identifier: LGPL-3.0-or-later

#include "notifyhelpers.h"

#include <cstring>

#include <QDBusArgument>
#include <QRegularExpression>
#include <QUrl>

namespace notifyhelpers {

QString sanitize_markup(const QString &body) {
    static const QRegularExpression tag("<(/?)(b|i|u|a|br|img)\\b([^>]*?)(/?)>", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression href("\\bhref\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)')", QRegularExpression::CaseInsensitiveOption);
    auto text = [](QString t) {
        t.replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&apos;", "'").replace("&amp;", "&");
        return t.toHtmlEscaped().replace('\n', "<br>");
    };
    QString out;
    int pos = 0;
    auto it = tag.globalMatch(body);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += text(body.mid(pos, m.capturedStart() - pos));
        pos = m.capturedEnd();
        const QString name = m.captured(2).toLower();
        const bool closing = !m.captured(1).isEmpty();
        if (name == "img") continue;
        if (name == "br") { out += "<br>"; continue; }
        if (name == "a" && !closing) {
            const QRegularExpressionMatch h = href.match(m.captured(3));
            QString url = (h.hasMatch() ? (h.captured(1).isEmpty() ? h.captured(2) : h.captured(1)) : QString()).trimmed();
            url.replace("&amp;", "&");
            const QString scheme = QUrl(url).scheme().toLower();
            if (scheme == "http" || scheme == "https" || scheme == "mailto") {
                out += "<a href=\"" + url.toHtmlEscaped() + "\">";
                continue;
            }
            out += "<a>"; // keeps </a> balanced
            continue;
        }
        out += closing ? "</" + name + ">" : "<" + name + ">";
    }
    return out + text(body.mid(pos));
}

QImage decode_image_data(int width, int height, int rowstride, bool has_alpha,
                         int bits_per_sample, int channels, const QByteArray &data) {
    constexpr int max_dim = 4096;
    if (width <= 0 || height <= 0 || width > max_dim || height > max_dim || bits_per_sample != 8)
        return {};

    QImage::Format fmt = QImage::Format_Invalid;
    if (has_alpha && channels == 4) fmt = QImage::Format_RGBA8888;
    else if (!has_alpha && channels == 3) fmt = QImage::Format_RGB888;
    else if (!has_alpha && channels == 4) fmt = QImage::Format_RGBX8888;
    else return {};

    // GdkPixbuf may omit trailing rowstride padding on the last row.
    const qint64 line_bytes = qint64(width) * channels;
    if (rowstride < line_bytes || data.size() < qint64(height - 1) * rowstride + line_bytes)
        return {};

    QImage img(width, height, fmt);
    if (img.isNull())
        return {};
    for (int y = 0; y < height; ++y)
        std::memcpy(img.scanLine(y), data.constData() + qint64(y) * rowstride, size_t(line_bytes));
    return img;
}

QImage decode_image_data(const QVariant &v) {
    if (!v.isValid() || v.userType() != qMetaTypeId<QDBusArgument>())
        return {};
    const QDBusArgument arg = v.value<QDBusArgument>();
    if (arg.currentType() != QDBusArgument::StructureType
        || arg.currentSignature() != QLatin1String("(iiibiiay)"))
        return {};

    int width = 0, height = 0, rowstride = 0, bits_per_sample = 0, channels = 0;
    bool has_alpha = false;
    QByteArray data;
    arg.beginStructure();
    arg >> width >> height >> rowstride >> has_alpha >> bits_per_sample >> channels >> data;
    arg.endStructure();

    return decode_image_data(width, height, rowstride, has_alpha, bits_per_sample, channels, data);
}

} // namespace notifyhelpers
