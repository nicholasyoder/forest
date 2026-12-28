// SPDX-License-Identifier: LGPL-3.0-or-later

#include "fstyleloader.h"
#include "loginui.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QList>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QTextStream>
#include <QTimer>
#include <QVBoxLayout>
#include <QtMath>
#include <utility>

#include <pwd.h>

namespace loginui {

namespace {

constexpr int ClockShadowRadius = 4;
constexpr int ClockShadowPasses = 3;
// Reserve room around the glyphs so the blur never clips at any DPR >= 1.
constexpr int ClockShadowMargin = ClockShadowRadius * ClockShadowPasses + 3;

void boxBlurPass(const QList<int> &src, QList<int> &tmp, QList<int> &dst, int w, int h, int r)
{
    const int denom = 2 * r + 1;
    const int half = denom / 2;

    for (int y = 0; y < h; ++y) {
        const int row = y * w;
        int sum = 0;
        for (int i = 0; i <= qMin(w - 1, r); ++i)
            sum += src[row + i];
        for (int x = 0; x < w; ++x) {
            tmp[row + x] = (sum + half) / denom;
            if (x + r + 1 < w)
                sum += src[row + x + r + 1];
            if (x - r >= 0)
                sum -= src[row + x - r];
        }
    }

    for (int x = 0; x < w; ++x) {
        int sum = 0;
        for (int j = 0; j <= qMin(h - 1, r); ++j)
            sum += tmp[j * w + x];
        for (int y = 0; y < h; ++y) {
            dst[y * w + x] = (sum + half) / denom;
            if (y + r + 1 < h)
                sum += tmp[(y + r + 1) * w + x];
            if (y - r >= 0)
                sum -= tmp[(y - r) * w + x];
        }
    }
}

// Blurred copy of `src`'s alpha channel tinted with `color`.
QImage shadowOf(const QImage &src, const QColor &color, int r, int passes)
{
    const int w = src.width();
    const int h = src.height();
    QList<int> a(w * h), tmp(w * h), b(w * h);
    for (int y = 0; y < h; ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        for (int x = 0; x < w; ++x)
            a[y * w + x] = qAlpha(line[x]);
    }
    for (int p = 0; p < passes; ++p) {
        boxBlurPass(a, tmp, b, w, h, r);
        a.swap(b);
    }

    QImage out(w, h, QImage::Format_ARGB32_Premultiplied);
    out.setDevicePixelRatio(src.devicePixelRatio());
    const int cr = color.red();
    const int cg = color.green();
    const int cb = color.blue();
    for (int y = 0; y < h; ++y) {
        auto *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < w; ++x)
            line[x] = qPremultiply(qRgba(cr, cg, cb, a[y * w + x] * 7 / 10));
    }
    return out;
}

} // namespace

QPixmap circularAvatar(const QString &path, int size, const QString &fallback)
{
    QPixmap result(size, size);
    result.fill(Qt::transparent);
    QPainter p(&result);
    p.setRenderHint(QPainter::Antialiasing);

    QPixmap src;
    if (!path.isEmpty())
        src.load(path);

    if (!src.isNull()) {
        src = src.scaled(size, size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
        QPainterPath clip;
        clip.addEllipse(0, 0, size, size);
        p.setClipPath(clip);
        p.drawPixmap((size - src.width()) / 2, (size - src.height()) / 2, src);
    } else {
        p.setBrush(QColor(90, 90, 90));
        p.setPen(Qt::NoPen);
        p.drawEllipse(0, 0, size, size);
        p.setPen(Qt::white);
        QFont f;
        f.setPixelSize(size / 2);
        f.setBold(true);
        p.setFont(f);
        QString ch = fallback.isEmpty() ? "?" : fallback.left(1).toUpper();
        p.drawText(QRect(0, 0, size, size), Qt::AlignCenter, ch);
    }
    return result;
}

QString displayName(const passwd *pw)
{
    const QString name = QString::fromLocal8Bit(pw->pw_gecos).split(',').first().trimmed();
    return name.isEmpty() ? QString::fromLocal8Bit(pw->pw_name) : name;
}

QString faceIconPath(const QString &username, const QString &homeDir)
{
    QString facePath = homeDir + "/.face";
    if (QFileInfo::exists(facePath))
        return facePath;

    QFile accountsFile("/var/lib/AccountsService/users/" + username);
    if (accountsFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream as(&accountsFile);
        while (!as.atEnd()) {
            QString l = as.readLine();
            if (l.startsWith("Icon="))
                return l.mid(5).trimmed();
        }
    }
    return {};
}

Card::Card(QWidget *parent)
    : QFrame(parent)
{
    setObjectName("loginCard");
    new QVBoxLayout(this);
    layout()->setSpacing(fstyleloader::scalePx(8));
}

void Card::addWidget(QWidget *widget)
{
    layout()->addWidget(widget);
}

void Card::addLayout(QLayout *layout)
{
    static_cast<QVBoxLayout *>(this->layout())->addLayout(layout);
}

Clock::Clock(QWidget *parent)
    : QLabel(parent)
{
    setObjectName("loginClock");
    setAlignment(Qt::AlignCenter);
    setMargin(ClockShadowMargin);
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &Clock::tick);
    timer->start(1000);
    tick();
}

void Clock::tick()
{
    setText(QDateTime::currentDateTime().toString("hh:mm"));
}

void Clock::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    drawFrame(&painter);
    if (text().isEmpty() || size().isEmpty())
        return;
    updateCache();
    if (!m_cache.isNull())
        painter.drawPixmap(0, 0, m_cache);
}

void Clock::updateCache()
{
    const QString currentText = text();
    const QSize currentSize = size();
    const QRect textRect = contentsRect().adjusted(margin(), margin(), -margin(), -margin());
    const Qt::Alignment align = QStyle::visualAlignment(layoutDirection(), alignment());
    const qreal dpr = devicePixelRatioF();
    const QFont currentFont = font();
    const QColor fg = palette().color(foregroundRole());

    if (!m_cache.isNull()
        && m_cachedText == currentText
        && m_cachedSize == currentSize
        && m_cachedTextRect == textRect
        && m_cachedAlignment == align
        && qFuzzyCompare(m_cachedDpr, dpr)
        && m_cachedFont == currentFont
        && m_cachedColor == fg)
        return;

    const QSize physSize(qRound(currentSize.width() * dpr), qRound(currentSize.height() * dpr));
    if (physSize.isEmpty()) {
        m_cache = {};
        return;
    }

    QImage textImg(physSize, QImage::Format_ARGB32_Premultiplied);
    textImg.setDevicePixelRatio(dpr);
    textImg.fill(Qt::transparent);
    {
        QPainter p(&textImg);
        p.setFont(currentFont);
        p.setPen(fg);
        p.drawText(textRect, align, currentText);
    }

    const QColor shadowColor = qGray(fg.rgb()) < 128 ? Qt::white : Qt::black;
    const int radius = qMax(1, qRound(ClockShadowRadius * dpr));
    QPixmap result = QPixmap::fromImage(shadowOf(textImg, shadowColor, radius, ClockShadowPasses));
    {
        QPainter p(&result);
        p.drawImage(0, 0, textImg);
    }

    m_cache = std::move(result);
    m_cachedText = currentText;
    m_cachedSize = currentSize;
    m_cachedTextRect = textRect;
    m_cachedAlignment = align;
    m_cachedDpr = dpr;
    m_cachedFont = currentFont;
    m_cachedColor = fg;
}

} // namespace loginui
