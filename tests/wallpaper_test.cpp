// SPDX-License-Identifier: LGPL-3.0-or-later

#include "test.h"
#include "wallpaper.h"

#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QTemporaryDir>

int main(int argc, char **argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app(argc, argv);

    // 1. Default shipped SVG loads in 16-bit at its 4K intrinsic size.
    const QString defaultSvg = QStringLiteral(FOREST_SOURCE_DIR "/usr/share/wallpapers/forest/forest.svg");
    const QImage shipped = wallpaper::loadImage(defaultSvg);
    EXPECT(!shipped.isNull(), "default forest.svg loads");
    EXPECT(shipped.size() == QSize(3840, 2160), "default forest.svg renders at 4K");
    EXPECT(shipped.depth() > 32, "default forest.svg keeps 16-bit depth before render");
    const QImage rendered1080 = wallpaper::render(shipped, wallpaper::Mode::Fill, QSize(1920, 1080));
    EXPECT(rendered1080.size() == QSize(1920, 1080) && rendered1080.format() == QImage::Format_RGB32,
           "rendered 1080p wallpaper is RGB32");

    // 2. Extensionless SVG (like /var/lib/forest/login/wallpaper) still takes the 16-bit SVG path.
    QTemporaryDir tmp;
    EXPECT(tmp.isValid(), "temp dir valid");
    const QString extless = tmp.filePath("wallpaper");
    EXPECT(QFile::copy(defaultSvg, extless), "copy svg without extension");
    const QImage loadedExtless = wallpaper::loadImage(extless);
    EXPECT(!loadedExtless.isNull() && loadedExtless.size() == QSize(3840, 2160) && loadedExtless.depth() > 32,
           "extensionless svg loads via 16-bit path");

    // 3. Dark shallow gradient stays dithered smoothly both at 1:1 and when downscaled 2x, while flat colour stays exact.
    const QString gradPath = tmp.filePath("grad.svg");
    {
        QFile f(gradPath);
        EXPECT(f.open(QIODevice::WriteOnly), "write gradient svg");
        f.write(R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="512" height="64" viewBox="0 0 512 64">
          <defs>
            <linearGradient id="g" x1="0" y1="0" x2="1" y2="0">
              <stop offset="0%" stop-color="#141615"/>
              <stop offset="100%" stop-color="#1a1c1b"/>
            </linearGradient>
          </defs>
          <rect x="0" y="0" width="512" height="32" fill="url(#g)"/>
          <rect x="0" y="32" width="512" height="32" fill="#171918"/>
        </svg>)svg");
    }
    const QImage gradSrc = wallpaper::loadImage(gradPath);
    EXPECT(!gradSrc.isNull() && gradSrc.size() == QSize(512, 64) && gradSrc.depth() > 32,
           "gradient svg loads in 16-bit");

    auto checkRenderedGradient = [](const QImage &img, const char *label) {
        // Undithered 6-level gradient has at most ~6 value changes on a row; dithered has many.
        int changes = 0;
        const int gradY = img.height() / 4;
        for (int x = 1; x < img.width(); ++x) {
            if (qRed(img.pixel(x, gradY)) != qRed(img.pixel(x - 1, gradY)))
                ++changes;
        }
        EXPECT(changes > 80, label);

        // Flat solid #171918 bottom half stays noiseless.
        bool flatExact = true;
        const int flatY = (img.height() * 3) / 4;
        for (int x = 0; x < img.width(); ++x) {
            if (img.pixel(x, flatY) != qRgba(0x17, 0x19, 0x18, 0xff)) {
                flatExact = false;
                break;
            }
        }
        EXPECT(flatExact, "flat solid colour stays exact without dither noise");
    };

    checkRenderedGradient(wallpaper::render(gradSrc, wallpaper::Mode::Fill, QSize(512, 64)),
                          "1:1 rendered gradient transitions smoothly");
    checkRenderedGradient(wallpaper::render(gradSrc, wallpaper::Mode::Fill, QSize(256, 32)),
                          "2x downscaled gradient retains full dithering instead of banding");

    return foresttest::finish("wallpaper");
}
