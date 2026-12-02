// SPDX-License-Identifier: LGPL-3.0-or-later

#include "graphwidget.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <cmath>

void graphwidget::setSampleStep(qreal px)
{
    sampleStep = qMax(1.0, px);
    trim();
    update();
}

void graphwidget::setHistoryCapacity(int count)
{
    historyCapacity = qMax(0, count);
    trim();
}

void graphwidget::setShowGrid(bool show)
{
    if (showGrid == show)
        return;
    showGrid = show;
    update();
}

void graphwidget::setVerticalGradient(const QList<QPair<qreal, QColor>> &stops)
{
    gradientStops = stops;
    update();
}

void graphwidget::setSeriesSamples(int series, const QList<qreal> &history)
{
    if (series < 0 || series >= samples.size())
        return;
    QList<qreal> bounded;
    bounded.reserve(history.size());
    for (qreal v : history)
        bounded.append(std::isfinite(v) ? qBound(0.0, v, 1.0) : 0.0);
    samples[series] = std::move(bounded);
    trim();
    update();
}

void graphwidget::setupgraphs(const QList<QColor> &gcolors, const QColor &gbackcolor)
{
    if (samples.size() != gcolors.size())
        samples = QList<QList<qreal>>(gcolors.size());
    colors = gcolors;
    backcolor = gbackcolor;
    update();
}

void graphwidget::updategraph(const QList<qreal> &newvalues)
{
    if (newvalues.count() != samples.count()) return;

    for (int i = 0; i < samples.count(); i++) {
        qreal v = newvalues[i];
        samples[i].append(std::isfinite(v) ? qBound(0.0, v, 1.0) : 0.0);
    }
    trim();
    update();
}

void graphwidget::clear()
{
    for (QList<qreal> &s : samples)
        s.clear();
    update();
}

void graphwidget::trim()
{
    int limit = qMax(1, int(std::ceil(qMax(1, width()) / sampleStep)) + 1);
    if (historyCapacity > limit)
        limit = historyCapacity;
    for (QList<qreal> &s : samples)
        if (s.count() > limit)
            s.remove(0, s.count() - limit);
}

void graphwidget::resizeEvent(QResizeEvent *)
{
    trim();
}

void graphwidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), backcolor);
    painter.setRenderHint(QPainter::Antialiasing);

    const qreal w = width(), h = height();
    if (w <= 0 || h <= 0)
        return;

    if (showGrid) {
        const QColor ref = backcolor.alpha() > 0 ? backcolor : palette().color(QPalette::Window);
        const QColor gridColor = ref.lightnessF() > 0.5 ? QColor(0, 0, 0, 28) : QColor(255, 255, 255, 28);
        painter.setRenderHint(QPainter::Antialiasing, false);
        painter.setPen(QPen(gridColor, 1.0));
        for (qreal frac : {0.25, 0.5, 0.75}) {
            const qreal y = std::floor(h * frac) + 0.5;
            painter.drawLine(QPointF(0, y), QPointF(w, y));
        }
        painter.setRenderHint(QPainter::Antialiasing, true);
    }

    const int maxVisible = int(std::ceil(w / sampleStep)) + 1;
    for (int g = 0; g < samples.count(); g++) {
        const QList<qreal> &s = samples[g];
        const int n = s.count();
        if (n == 0) continue;

        // Polyline through sample centres, not steps: vertical edges would land
        // on half device pixels at 1.5x. Ends extend flat to the widget edges.
        const int visible = qMin(n, maxVisible);
        const int start = n - visible;
        const qreal x0 = w - visible * sampleStep;

        QPainterPath fillPath(QPointF(x0, h));
        QPainterPath linePath;
        const qreal yFirst = h * (1.0 - s[start]);
        fillPath.lineTo(x0, yFirst);
        linePath.moveTo(x0, yFirst);
        for (int i = 0; i < visible; i++) {
            const QPointF pt(x0 + (i + 0.5) * sampleStep, h * (1.0 - s[start + i]));
            fillPath.lineTo(pt);
            linePath.lineTo(pt);
        }
        const qreal yLast = h * (1.0 - s[n - 1]);
        fillPath.lineTo(w, yLast);
        linePath.lineTo(w, yLast);
        fillPath.lineTo(w, h);
        fillPath.closeSubpath();

        if (g == 0 && !gradientStops.isEmpty()) {
            QLinearGradient fillGrad(0, h, 0, 0);
            QLinearGradient lineGrad(0, h, 0, 0);
            for (const auto &stop : gradientStops) {
                QColor fillColor = stop.second;
                fillColor.setAlpha(qRound(fillColor.alpha() * 0.75));
                fillGrad.setColorAt(stop.first, fillColor);
                lineGrad.setColorAt(stop.first, stop.second);
            }
            painter.fillPath(fillPath, fillGrad);
            painter.strokePath(linePath, QPen(QBrush(lineGrad), 1.5));
        } else {
            const QColor c = colors.value(g);
            painter.fillPath(fillPath, c);
            if (showGrid && c.alpha() > 0 && c.alpha() < 255) {
                QColor stroke = c;
                stroke.setAlpha(qMin(255, c.alpha() + 90));
                painter.strokePath(linePath, QPen(stroke, 1.25));
            }
        }
    }
}
