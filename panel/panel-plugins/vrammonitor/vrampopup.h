// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef VRAMPOPUP_H
#define VRAMPOPUP_H

#include <QColor>
#include <QWidget>

#include "gpumetrics.h"

class ElidedLabel;
class QFrame;
class QLabel;
class graphwidget;

class VramPopup : public QWidget
{
    Q_OBJECT

public:
    explicit VramPopup(QWidget *parent = nullptr);

    void setColors(const QColor &vramColor, const QColor &gttColor, const QColor &background);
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
    bool applyPrimaryAndGtt(const QString &deviceName, const gpumetrics::GpuSample &sample, bool pushGraph);
    bool applyDetailRows(const gpumetrics::GpuSample &sample);
    bool setTempValue(DetailRow &row, std::optional<double> tempC);

    QColor m_vramColor = QColor(180, 90, 255);
    QColor m_gttColor = QColor(95, 45, 145);
    QColor m_bgColor = Qt::black;

    QLabel *m_emptyLabel = nullptr;

    QFrame *m_vramCard = nullptr;
    QLabel *m_vramTitle = nullptr;
    QLabel *m_vramValue = nullptr;
    ElidedLabel *m_vramSubtitle = nullptr;
    graphwidget *m_vramGraph = nullptr;

    QFrame *m_gttCard = nullptr;
    QLabel *m_gttValue = nullptr;
    QLabel *m_gttSubtitle = nullptr;
    graphwidget *m_gttGraph = nullptr;

    QFrame *m_detailsCard = nullptr;
    DetailRow m_memClockRow;
    DetailRow m_memBusyRow;
    DetailRow m_memTempRow;
    DetailRow m_tempRow;
    DetailRow m_powerRow;
    DetailRow m_gpuUsageRow;
};

#endif // VRAMPOPUP_H
