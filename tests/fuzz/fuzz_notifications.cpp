// SPDX-License-Identifier: LGPL-3.0-or-later

#include "fuzz.h"
#include "services/services-app/notifications/notifyhelpers.h"

#include <QByteArray>
#include <QImage>
#include <QRegularExpression>
#include <QString>

#include <cstring>

namespace {

int readInt(const uint8_t *p) {
    int v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size == 0)
        return 0;

    // Mode 0: sanitize_markup on arbitrary UTF-8.
    const QString input = QString::fromUtf8(reinterpret_cast<const char *>(data), static_cast<qsizetype>(size));
    const QString sanitized = notifyhelpers::sanitize_markup(input);

    // Functional invariants: no raw <script> or <img> tag, and every href uses http/https/mailto.
    static const QRegularExpression forbiddenTag(QStringLiteral("<\\s*/?\\s*(script|img)\\b"),
                                                 QRegularExpression::CaseInsensitiveOption);
    FOREST_FUZZ_CHECK(!forbiddenTag.match(sanitized).hasMatch());

    static const QRegularExpression hrefRe(QStringLiteral("<a\\s+href=\"([^\"]*)\">"));
    auto it = hrefRe.globalMatch(sanitized);
    while (it.hasNext()) {
        const QString url = it.next().captured(1).toLower();
        FOREST_FUZZ_CHECK(url.startsWith(QLatin1String("http:"))
                          || url.startsWith(QLatin1String("https:"))
                          || url.startsWith(QLatin1String("mailto:")));
    }

    // Mode 1: decode_image_data from packed fields + pixel payload.
    if (size >= 21) {
        const int width = readInt(data);
        const int height = readInt(data + 4);
        const int rowstride = readInt(data + 8);
        const int bits = readInt(data + 12);
        const int channels = readInt(data + 16);
        const bool hasAlpha = (data[20] & 1) != 0;
        const QByteArray payload(reinterpret_cast<const char *>(data + 21),
                                 static_cast<qsizetype>(size - 21));
        const QImage img = notifyhelpers::decode_image_data(width, height, rowstride, hasAlpha, bits, channels, payload);
        if (!img.isNull()) {
            FOREST_FUZZ_CHECK(img.width() == width && img.height() == height);
            FOREST_FUZZ_CHECK(img.width() > 0 && img.width() <= 4096);
            FOREST_FUZZ_CHECK(img.height() > 0 && img.height() <= 4096);
            FOREST_FUZZ_CHECK(bits == 8);
        }
    }
    return 0;
}
