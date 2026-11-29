// SPDX-License-Identifier: LGPL-3.0-or-later

#include "foresticonengine.h"

#include <QFile>
#include <QGuiApplication>
#include <QPainter>
#include <QPalette>
#include <QPixmapCache>
#include <QSvgRenderer>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QtMath>
#include <private/xdgiconloader/xdgiconloader_p.h>

namespace {

bool isSvgFile(const QString &path)
{
    return path.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive);
}

bool isSymbolicSvg(const QString &path)
{
    return path.endsWith(QLatin1String("-symbolic.svg"), Qt::CaseInsensitive)
        || path.endsWith(QLatin1String("-symbolic-rtl.svg"), Qt::CaseInsensitive);
}

QByteArray injectColorScheme(const QByteArray &raw, const QString &textCol,
                             const QString &bgCol, const QString &highlightCol,
                             bool *injected)
{
    *injected = false;
    if (!raw.contains("current-color-scheme"))
        return raw;

    const QString styleSheet = QStringLiteral(
        "\n.ColorScheme-Text, .ColorScheme-ButtonText { color: %1; }"
        "\n.ColorScheme-Background { color: %2; }"
        "\n.ColorScheme-Highlight, .ColorScheme-Accent { color: %3; }")
        .arg(textCol, bgCol, highlightCol);

    QByteArray out;
    out.reserve(raw.size() + styleSheet.size() + 64);
    QXmlStreamReader reader(raw);
    QXmlStreamWriter writer(&out);

    while (!reader.atEnd()) {
        if (reader.readNext() == QXmlStreamReader::StartElement
            && reader.qualifiedName() == QLatin1String("style")
            && reader.attributes().value(QLatin1String("id")) == QLatin1String("current-color-scheme")) {
            const auto attribs = reader.attributes();
            QString origData;
            while (!reader.atEnd() && reader.tokenType() != QXmlStreamReader::EndElement) {
                if (reader.tokenType() == QXmlStreamReader::Characters)
                    origData += reader.text();
                reader.readNext();
            }
            writer.writeStartElement(QLatin1String("style"));
            writer.writeAttributes(attribs);
            writer.writeCharacters(origData);
            writer.writeCharacters(styleSheet);
            writer.writeEndElement();
            *injected = true;
        } else if (reader.tokenType() != QXmlStreamReader::Invalid) {
            writer.writeCurrentToken(reader);
        }
    }

    if (reader.hasError() || !*injected) {
        *injected = false;
        return raw;
    }
    return out;
}

QPixmap renderSvg(const QString &filename, const QSize &size,
                  QIcon::Mode mode, QIcon::State state, qreal scale)
{
    const int pixelSize = qRound(qMin(size.width(), size.height()) * scale);
    if (pixelSize <= 0)
        return {};

    const QPalette pal = QGuiApplication::palette();
    QColor textColor, bgColor, highlightColor;
    if (mode == QIcon::Disabled) {
        textColor = pal.color(QPalette::Disabled, QPalette::WindowText);
        bgColor = pal.color(QPalette::Disabled, QPalette::Window);
        highlightColor = pal.color(QPalette::Disabled, QPalette::Highlight);
    } else if (mode == QIcon::Selected) {
        textColor = pal.color(QPalette::HighlightedText);
        bgColor = pal.color(QPalette::Highlight);
        highlightColor = pal.color(QPalette::Highlight);
    } else {
        textColor = pal.color(QPalette::WindowText);
        bgColor = pal.color(QPalette::Window);
        highlightColor = pal.color(QPalette::Highlight);
    }

    const QString txtCol = textColor.name();
    const QString bgCol = bgColor.name();
    const QString hiCol = highlightColor.name();

    const QString cacheKey = QStringLiteral("forest_svg_%1_%2_%3_%4x%5_%6_%7_%8_%9")
        .arg(filename)
        .arg(int(mode))
        .arg(int(state))
        .arg(size.width())
        .arg(size.height())
        .arg(qRound(scale * 1000))
        .arg(txtCol, bgCol, hiCol);

    QPixmap pm;
    if (QPixmapCache::find(cacheKey, &pm))
        return pm;

    QFile file(filename);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    const QByteArray raw = file.readAll();

    bool injected = false;
    const QByteArray svgData = injectColorScheme(raw, txtCol, bgCol, hiCol, &injected);

    pm = QPixmap(pixelSize, pixelSize);
    pm.fill(Qt::transparent);

    QSvgRenderer renderer(svgData);
    if (renderer.isValid()) {
        QSizeF targetSize = renderer.defaultSize();
        if (targetSize.isEmpty())
            targetSize = QSizeF(pixelSize, pixelSize);
        else
            targetSize.scale(QSizeF(pixelSize, pixelSize), Qt::KeepAspectRatio);
        const QRectF targetRect((pixelSize - targetSize.width()) / 2.0,
                                (pixelSize - targetSize.height()) / 2.0,
                                targetSize.width(), targetSize.height());

        QPainter p(&pm);
        renderer.render(&p, targetRect);
        // GNOME-style *-symbolic.svg icons hardcode a dark fill instead of current-color-scheme.
        if (!injected && isSymbolicSvg(filename)) {
            p.setCompositionMode(QPainter::CompositionMode_SourceIn);
            p.fillRect(pm.rect(), textColor);
        }
    }

    // Round-trip through QIcon so Qt applies DPR and Disabled/Selected style effects.
    pm = QIcon(pm).pixmap(size, scale, mode, state);
    QPixmapCache::insert(cacheKey, pm);
    return pm;
}

} // namespace

ForestIconEngine::ForestIconEngine(const QString &iconName)
    : m_iconName(iconName)
{
}

ForestIconEngine::ForestIconEngine(const ForestIconEngine &other)
    : QIconEngine(other)
    , m_iconName(other.m_iconName)
{
}

QIconEngine *ForestIconEngine::clone() const
{
    return new ForestIconEngine(*this);
}

QString ForestIconEngine::key() const
{
    return QStringLiteral("ForestIconEngine");
}

bool ForestIconEngine::read(QDataStream &in)
{
    in >> m_iconName;
    m_key = 0;
    return true;
}

bool ForestIconEngine::write(QDataStream &out) const
{
    out << m_iconName;
    return true;
}

void ForestIconEngine::ensureLoaded()
{
    if (QIconLoader::instance()->themeKey() != m_key) {
        m_info = XdgIconLoader::instance()->loadIcon(m_iconName);
        m_key = QIconLoader::instance()->themeKey();
    }
}

QString ForestIconEngine::iconName()
{
    ensureLoaded();
    return m_info.iconName;
}

bool ForestIconEngine::isNull()
{
    ensureLoaded();
    return m_info.entries.empty();
}

void ForestIconEngine::paint(QPainter *painter, const QRect &rect,
                             QIcon::Mode mode, QIcon::State state)
{
    const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF()
                                        : qApp->devicePixelRatio();
    painter->drawPixmap(rect, scaledPixmap(rect.size(), mode, state, dpr));
}

QPixmap ForestIconEngine::pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state)
{
    return scaledPixmap(size, mode, state, 1.0);
}

QPixmap ForestIconEngine::scaledPixmap(const QSize &size, QIcon::Mode mode,
                                       QIcon::State state, qreal scale)
{
    ensureLoaded();
    const int integerScale = qMax(1, qCeil(scale));
    QIconLoaderEngineEntry *entry = QIconLoaderEngine::entryForSize(m_info, size, integerScale);
    if (!entry)
        return {};
    if (isSvgFile(entry->filename))
        return renderSvg(entry->filename, size, mode, state, scale);
    return entry->pixmap(size, mode, state, scale);
}

QSize ForestIconEngine::actualSize(const QSize &size, QIcon::Mode mode, QIcon::State state)
{
    Q_UNUSED(mode);
    Q_UNUSED(state);
    ensureLoaded();

    QIconLoaderEngineEntry *entry = QIconLoaderEngine::entryForSize(m_info, size);
    if (!entry)
        return {0, 0};

    const QIconDirInfo &dir = entry->dir;
    if (dir.type == QIconDirInfo::Scalable || isSvgFile(entry->filename))
        return size;
    if (dir.type == QIconDirInfo::Fallback)
        return QIcon(entry->filename).actualSize(size, mode, state);
    const int dirSize = dir.size > 0 ? dir.size * dir.scale : qMin(size.width(), size.height());
    const int result = qMin(dirSize, qMin(size.width(), size.height()));
    return {result, result};
}

QList<QSize> ForestIconEngine::availableSizes(QIcon::Mode mode, QIcon::State state)
{
    Q_UNUSED(mode);
    Q_UNUSED(state);
    ensureLoaded();

    QList<QSize> sizes;
    sizes.reserve(qsizetype(m_info.entries.size()));
    for (const auto &entry : m_info.entries) {
        if (entry->dir.type == QIconDirInfo::Fallback)
            sizes.append(QIcon(entry->filename).availableSizes());
        else if (entry->dir.size > 0)
            sizes.append(QSize(entry->dir.size, entry->dir.size));
    }
    return sizes;
}
