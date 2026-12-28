// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SENSORWIDGET_H
#define SENSORWIDGET_H

#include "panelbutton.h"
#include "panelpluginterface.h"
#include "popup.h"
#include "sensor/sensors.h"
#include "sensorbar.h"
#include "sensorspopup.h"

#include <QBoxLayout>
#include <QColor>
#include <QFrame>
#include <QLabel>
#include <QTimer>

class SensorTempLabel;

class SensorWidget : public panelbutton, public PanelApplet
{
    Q_OBJECT

public:
    explicit SensorWidget(const PanelAppletContext &context, QWidget *parent = nullptr);
    ~SensorWidget() override;

    QWidget *widget() override { return this; }
    void reloadSettings() override { loadSettings(); }
    void onPanelEdgeChanged(Qt::Edge edge, Qt::Orientation orientation) override;
    void onPanelScaleChanged(qreal scale) override;

private slots:
    void updateSensor();
    void loadSettings();
    void togglePopup();
    double celsius2fahrenheit(double celsius);

private:
    void applyBarOrientation(Qt::Orientation panelOrientation);
    void applyBarGeometry();
    QString formatTemp(double celsius);
    void updatePopupSensors();

    SensorTempLabel *tempLabel = nullptr;
    SensorsPopup *popupContent = nullptr;
    QFrame *bars = nullptr;
    QBoxLayout *barlayout = nullptr;
    QList<SensorBar*> barlist;
    popup *popupbox = nullptr;

    Sensors *mSensors = nullptr;
    std::vector<Chip> mDetectedChips;

    bool mFahrenheit = false;
    int mTimeUpdat = 3000;
    QString shownsensor;
    double iconTemp = 0;
    QString displaytype;
    QString instanceId;
    int warningtemp = 0;
    int criticaltemp = 0;
    int barwidth = 0;
    int barspacing = 0;
    int margin = 0;
    int maxtemp = 0;
    QTimer *timer = nullptr;
    QList<int> temps;
    QStringList hiddensensors;
    QList<SensorDescriptor> popupsensors;
    QColor backcolor;
    Qt::Orientation barorientation = Qt::Vertical;
    qreal panelScale = 1.0;
};

class SensorsFactory : public QObject, public PanelAppletFactory
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_APPLET_FACTORY_IID FILE "sensors.json")
    Q_INTERFACES(PanelAppletFactory)

public:
    PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) override {
        return new SensorWidget(context, parent);
    }
};

#endif // SENSORWIDGET_H
