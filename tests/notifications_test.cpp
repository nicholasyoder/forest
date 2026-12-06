// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "services/services-app/notifications/notifyhelpers.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusMessage>
#include <QImage>
#include <QVariant>

namespace {

using notifyhelpers::decode_image_data;
using notifyhelpers::sanitize_markup;

struct ImageStruct {
    int width = 0;
    int height = 0;
    int rowstride = 0;
    bool hasAlpha = false;
    int bitsPerSample = 8;
    int channels = 4;
    QByteArray data;
};

QDBusArgument &operator<<(QDBusArgument &arg, const ImageStruct &img) {
    arg.beginStructure();
    arg << img.width << img.height << img.rowstride << img.hasAlpha
        << img.bitsPerSample << img.channels << img.data;
    arg.endStructure();
    return arg;
}

const QDBusArgument &operator>>(const QDBusArgument &arg, ImageStruct &img) {
    arg.beginStructure();
    arg >> img.width >> img.height >> img.rowstride >> img.hasAlpha
        >> img.bitsPerSample >> img.channels >> img.data;
    arg.endStructure();
    return arg;
}

} // namespace

Q_DECLARE_METATYPE(ImageStruct)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);

    // Allowlisted markup tags survive; attributes stripped except safe href; <img> dropped.
    EXPECT(sanitize_markup("<b>bold</b> <i>italic</i> <u>under</u><br/>line\nnext")
            == "<b>bold</b> <i>italic</i> <u>under</u><br>line<br>next",
        "allowlisted tags and newlines preserved");
    EXPECT(sanitize_markup("<B class=\"x\">UP</B> <img src=\"file:///etc/passwd\" alt=\"x\">ok")
            == "<b>UP</b> ok",
        "case-insensitive tags stripped of attrs and img dropped");

    // Safe URL schemes kept; dangerous/local schemes stripped while keeping <a> balanced.
    EXPECT(sanitize_markup("<a href=\"https://example.com/a?x=1&amp;y=2\">link</a>")
            == "<a href=\"https://example.com/a?x=1&amp;y=2\">link</a>",
        "https href kept with single-escaped ampersand");
    EXPECT(sanitize_markup("<a HREF='http://example.org'>http</a>")
            == "<a href=\"http://example.org\">http</a>",
        "single-quoted uppercase HREF kept");
    EXPECT(sanitize_markup("<a href=\"mailto:user@example.com\">mail</a>")
            == "<a href=\"mailto:user@example.com\">mail</a>",
        "mailto href kept");
    EXPECT(sanitize_markup("<a href=\"javascript:alert(1)\">xss</a>") == "<a>xss</a>",
        "javascript: URL rejected");
    EXPECT(sanitize_markup("<a href=\"file:///etc/passwd\">secret</a>") == "<a>secret</a>",
        "file: URL rejected");
    EXPECT(sanitize_markup("<a href=\"data:text/html,hi\">data</a>") == "<a>data</a>",
        "data: URL rejected");

    // Unknown HTML tags are escaped, never injected.
    EXPECT(sanitize_markup("<script>alert(1)</script>") == "&lt;script&gt;alert(1)&lt;/script&gt;",
        "script tag escaped");
    EXPECT(sanitize_markup("<a href=\"https://ex.com/\"><script>x</script></a>")
            == "<a href=\"https://ex.com/\">&lt;script&gt;x&lt;/script&gt;</a>",
        "script inside link escaped");

    // Entity handling: no double-unescaping of &amp;lt; and no double-escaping of &lt;.
    EXPECT(sanitize_markup("&lt;b&gt;literal&lt;/b&gt;") == "&lt;b&gt;literal&lt;/b&gt;",
        "escaped entities stay literal text");
    EXPECT(sanitize_markup("&amp;lt;script&amp;gt;") == "&amp;lt;script&amp;gt;",
        "&amp;lt; does not double-unescape into tag");
    EXPECT(sanitize_markup("a &amp; b & c") == "a &amp; b &amp; c",
        "ampersands normalized without double-escaping");

    // Valid image decoding: RGBA8888, RGB888, RGBX8888.
    {
        QByteArray rgba(2 * 8, '\0');
        rgba[0] = char(0x11); rgba[1] = char(0x22); rgba[2] = char(0x33); rgba[3] = char(0x44);
        rgba[8] = char(0xaa); rgba[9] = char(0xbb); rgba[10] = char(0xcc); rgba[11] = char(0xff);
        const QImage img = decode_image_data(2, 2, 8, true, 8, 4, rgba);
        EXPECT(!img.isNull() && img.format() == QImage::Format_RGBA8888, "RGBA8888 decoded");
        EXPECT(img.width() == 2 && img.height() == 2, "RGBA8888 dimensions");
        EXPECT(img.scanLine(0)[0] == 0x11 && img.scanLine(1)[0] == 0xaa, "RGBA8888 pixel bytes match");
    }
    {
        // GdkPixbuf omits trailing rowstride padding on the last row:
        // width=2, channels=3 -> line_bytes=6, rowstride=8, height=2 -> 8 + 6 = 14 bytes valid.
        QByteArray rgb(14, char(0x55));
        rgb[8] = char(0x99);
        const QImage img = decode_image_data(2, 2, 8, false, 8, 3, rgb);
        EXPECT(!img.isNull() && img.format() == QImage::Format_RGB888, "RGB888 unpadded last row accepted");
        EXPECT(img.scanLine(1)[0] == 0x99, "RGB888 second row offset uses rowstride");

        // One byte shorter must be rejected.
        EXPECT(decode_image_data(2, 2, 8, false, 8, 3, rgb.left(13)).isNull(), "truncated RGB888 rejected");
    }
    {
        const QByteArray rgbx(4, char(0x7f));
        const QImage img = decode_image_data(1, 1, 4, false, 8, 4, rgbx);
        EXPECT(!img.isNull() && img.format() == QImage::Format_RGBX8888, "RGBX8888 decoded");
    }

    // Malformed dimensions, rowstrides, channels, bits_per_sample.
    const QByteArray dummy(64, '\0');
    EXPECT(decode_image_data(0, 1, 4, true, 8, 4, dummy).isNull(), "width=0 rejected");
    EXPECT(decode_image_data(1, 0, 4, true, 8, 4, dummy).isNull(), "height=0 rejected");
    EXPECT(decode_image_data(-4, 4, 16, true, 8, 4, dummy).isNull(), "negative width rejected");
    EXPECT(decode_image_data(4097, 1, 4097 * 4, true, 8, 4, QByteArray(4097 * 4, '\0')).isNull(), "width > 4096 rejected");
    EXPECT(decode_image_data(1, 4097, 4, true, 8, 4, QByteArray(4097 * 4, '\0')).isNull(), "height > 4096 rejected");
    EXPECT(decode_image_data(2, 2, 8, true, 16, 4, dummy).isNull(), "bits_per_sample != 8 rejected");
    EXPECT(decode_image_data(2, 2, 8, true, 8, 3, dummy).isNull(), "has_alpha with 3 channels rejected");
    EXPECT(decode_image_data(2, 2, 8, false, 8, 2, dummy).isNull(), "unsupported channel count rejected");
    EXPECT(decode_image_data(2, 2, 7, true, 8, 4, dummy).isNull(), "rowstride < line_bytes rejected");
    EXPECT(decode_image_data(2, 2, 0x7fffffff, true, 8, 4, dummy).isNull(), "huge rowstride rejected without overflow");

    // Non-QDBusArgument QVariant rejected.
    EXPECT(decode_image_data(QVariant()).isNull(), "invalid QVariant rejected");
    EXPECT(decode_image_data(QVariant(QStringLiteral("not-an-image"))).isNull(), "string QVariant rejected");

    return foresttest::finish("notifications");
}
