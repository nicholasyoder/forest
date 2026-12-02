// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GRAPHWIDGET_H
#define GRAPHWIDGET_H

#include <QWidget>

class graphwidget : public QWidget
{
    Q_OBJECT

public slots:
    void setupgraphs(const QList<QColor> &gcolors, const QColor &gbackcolor);
    void updategraph(const QList<qreal> &newvalues);
    void clear();

protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;

private:
    void trim();

    // Per graph, oldest first, one sample per logical pixel of width.
    QList<QList<qreal>> samples;
    QList<QColor> colors;
    QColor backcolor;
};

#endif // GRAPHWIDGET_H
