// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAPHWIDGET_H
#define GRAPHWIDGET_H

#include <QColor>
#include <QList>
#include <QPair>
#include <QWidget>

class graphwidget : public QWidget
{
    Q_OBJECT

public:
    using QWidget::QWidget;

    void setSampleStep(qreal px);
    void setHistoryCapacity(int count);
    void setShowGrid(bool show);
    // Vertical gradient (0 = bottom, 1 = top) used to fill series 0 instead of a flat color.
    void setVerticalGradient(const QList<QPair<qreal, QColor>> &stops);
    void setSeriesSamples(int series, const QList<qreal> &history);

public slots:
    void setupgraphs(const QList<QColor> &gcolors, const QColor &gbackcolor);
    void updategraph(const QList<qreal> &newvalues);
    void clear();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    void trim();

    // Per graph, oldest first, spaced by sampleStep logical pixels.
    QList<QList<qreal>> samples;
    QList<QColor> colors;
    QList<QPair<qreal, QColor>> gradientStops;
    QColor backcolor;
    qreal sampleStep = 1.0;
    int historyCapacity = 0;
    bool showGrid = false;
};

#endif // GRAPHWIDGET_H
