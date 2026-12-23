// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SENSORSPOPUP_H
#define SENSORSPOPUP_H

#include <QColor>
#include <QHash>
#include <QList>
#include <QString>
#include <QWidget>

class QLabel;
class QScrollArea;
class QVBoxLayout;
class graphwidget;

struct SensorDescriptor {
    QString id;
    QString chip;
    QString label;
    bool operator==(const SensorDescriptor &other) const { return id == other.id; }
};

class SensorsPopup : public QWidget
{
    Q_OBJECT

public:
    explicit SensorsPopup(QWidget *parent = nullptr);

    void setSensors(const QList<SensorDescriptor> &sensors);
    void configure(const QColor &backColor, int maxTemp, int warningTemp,
                   int criticalTemp, bool fahrenheit, int updateIntervalMs);
    void addReading(const QString &id, double celsius);

private:
    struct SensorRow {
        QLabel *valueLabel = nullptr;
        graphwidget *graph = nullptr;
        QList<double> historyCelsius;
        bool hasReading = false;
        double lastCelsius = 0.0;
    };

    void updateRowLabel(SensorRow &row);
    void updateScrollHeight();
    QList<QPair<qreal, QColor>> gradientStops() const;
    QString formatTemp(double celsius) const;

    QColor m_backColor = Qt::black;
    int m_maxTemp = 110;
    int m_warningTemp = 70;
    int m_criticalTemp = 90;
    bool m_fahrenheit = false;
    qreal m_sampleStep = 3.0;

    QLabel *m_emptyLabel = nullptr;
    QScrollArea *m_scroll = nullptr;
    QWidget *m_container = nullptr;
    QVBoxLayout *m_listLayout = nullptr;
    QHash<QString, SensorRow> m_rows;
};

#endif // SENSORSPOPUP_H
