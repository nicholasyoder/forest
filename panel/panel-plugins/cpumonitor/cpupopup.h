// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CPUPOPUP_H
#define CPUPOPUP_H

#include <QColor>
#include <QHash>
#include <QList>
#include <QPair>
#include <QWidget>

class QGridLayout;
class QLabel;
class QScrollArea;
class graphwidget;

class CpuPopup : public QWidget
{
    Q_OBJECT

public:
    explicit CpuPopup(QWidget *parent = nullptr);

    void setColors(const QColor &foreground, const QColor &background);
    bool ensureCores(const QList<int> &coreIds);
    void addSample(qreal totalUsage, const QList<QPair<int, qreal>> &coreUsages);
    void setSubtitle(const QString &text);

private:
    struct CoreTile {
        QLabel *valueLabel = nullptr;
        graphwidget *graph = nullptr;
    };

    void rebuildCores(const QList<int> &coreIds);
    void updateScrollHeight();

    QColor m_fgColor = Qt::green;
    QColor m_bgColor = Qt::black;

    QLabel *m_totalValue = nullptr;
    QLabel *m_subtitle = nullptr;
    graphwidget *m_totalGraph = nullptr;

    QLabel *m_coresHeader = nullptr;
    QScrollArea *m_scroll = nullptr;
    QWidget *m_coresContainer = nullptr;
    QGridLayout *m_coresGrid = nullptr;

    QList<int> m_coreIds;
    QHash<int, CoreTile> m_coreTiles;
};

#endif // CPUPOPUP_H
