// SPDX-License-Identifier: LGPL-3.0-or-later

#include "graphwidget.h"

#include <QPainter>
#include <QPainterPath>
#include <cmath>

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
    for (QList<qreal> &s : samples)
        if (s.count() > width())
            s.remove(0, s.count() - width());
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
    for (int g = 0; g < samples.count(); g++) {
        const QList<qreal> &s = samples[g];
        const int n = s.count();
        if (n == 0) continue;

        // Polyline through sample centres, not steps: vertical edges would land
        // on half device pixels at 1.5x. Ends extend flat to the widget edges.
        const qreal x0 = w - n;
        QPainterPath path(QPointF(x0, h));
        path.lineTo(x0, h * (1 - s[0]));
        for (int i = 0; i < n; i++)
            path.lineTo(x0 + i + 0.5, h * (1 - s[i]));
        path.lineTo(w, h * (1 - s[n - 1]));
        path.lineTo(w, h);
        path.closeSubpath();

        painter.fillPath(path, colors.value(g));
    }
}
