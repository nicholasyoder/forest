// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef MEMORYPOPUP_H
#define MEMORYPOPUP_H

#include <QColor>
#include <QWidget>

class QFrame;
class QLabel;
class graphwidget;

struct MemorySample {
    double memTotalKB = 0.0;
    double memAvailableKB = 0.0;
    double cacheKB = 0.0;
    double swapTotalKB = 0.0;
    double swapFreeKB = 0.0;
};

class MemoryPopup : public QWidget
{
    Q_OBJECT

public:
    explicit MemoryPopup(QWidget *parent = nullptr);

    void setColors(const QColor &ramColor, const QColor &swapColor, const QColor &background);
    // Returns true if layout visibility changed (e.g. swap appeared/disappeared).
    bool addSample(const MemorySample &sample);

private:
    QColor m_ramColor = Qt::red;
    QColor m_swapColor = QColor(100, 0, 0);
    QColor m_bgColor = Qt::black;

    QLabel *m_ramValue = nullptr;
    QLabel *m_ramSubtitle = nullptr;
    graphwidget *m_ramGraph = nullptr;

    QLabel *m_swapValue = nullptr;
    QLabel *m_swapSubtitle = nullptr;
    QFrame *m_swapGraphFrame = nullptr;
    graphwidget *m_swapGraph = nullptr;
    bool m_hasSwap = true;
};

#endif // MEMORYPOPUP_H
