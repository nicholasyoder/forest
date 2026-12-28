// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef GPUPOPUP_H
#define GPUPOPUP_H

#include <QColor>
#include <QWidget>

#include "gpumetrics.h"

class ElidedLabel;
class QFrame;
class QLabel;
class graphwidget;

class GpuPopup : public QWidget
{
    Q_OBJECT

public:
    explicit GpuPopup(QWidget *parent = nullptr);

    void setColors(const QColor &foreground, const QColor &background);
    void clearHistory();
    // Return true when widget visibility changed so the host popup can resize.
    bool setUnavailable(const QString &message);
    bool addSample(const QString &deviceName, const gpumetrics::GpuSample &sample, bool applyDetails);
    bool updateDetails(const QString &deviceName, const gpumetrics::GpuSample &sample);

private:
    struct DetailRow {
        QWidget *row = nullptr;
        QLabel *value = nullptr;
        bool seen = false;
    };

    DetailRow makeDetailRow(const QString &label, QWidget *parent);
    bool applyHeader(const QString &deviceName, const gpumetrics::GpuSample &sample);
    bool applyDetailRows(const gpumetrics::GpuSample &sample);
    bool setTempValue(DetailRow &row, std::optional<double> tempC);

    QColor m_fgColor = QColor(0, 180, 255);
    QColor m_bgColor = Qt::black;

    QLabel *m_emptyLabel = nullptr;
    QFrame *m_mainCard = nullptr;
    QLabel *m_valueLabel = nullptr;
    ElidedLabel *m_subtitleLabel = nullptr;
    graphwidget *m_graph = nullptr;

    QFrame *m_detailsCard = nullptr;
    DetailRow m_coreClockRow;
    DetailRow m_memClockRow;
    DetailRow m_tempRow;
    DetailRow m_hotspotRow;
    DetailRow m_memTempRow;
    DetailRow m_powerRow;
    DetailRow m_fanRow;
    DetailRow m_vramRow;
};

#endif // GPUPOPUP_H
