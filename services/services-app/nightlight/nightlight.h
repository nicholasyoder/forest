// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef NIGHTLIGHT_H
#define NIGHTLIGHT_H

#include "nightlightconfig.h"

#include <QHash>
#include <QObject>
#include <QTimer>

class GammaControlManager;
class GammaOutput;
class QScreen;

class NightLight : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.nightlight")

public:
    explicit NightLight(QObject *parent = nullptr);
    ~NightLight() override;

    void setup();

public slots:
    Q_SCRIPTABLE void reload();
    Q_SCRIPTABLE void toggle();
    Q_SCRIPTABLE void preview(int kelvin);
    Q_SCRIPTABLE void stopPreview();
    Q_SCRIPTABLE int currentTemperature() const { return m_currentTemp; }
    Q_SCRIPTABLE bool enabled() const { return m_config.enabled; }
    Q_SCRIPTABLE bool supported() const;

signals:
    Q_SCRIPTABLE void stateChanged(int temperature, bool enabled, bool supported);

private slots:
    void onManagerActiveChanged();
    void onScreenAdded(QScreen *screen);
    void onScreenRemoved(QScreen *screen);
    void onDisplaysOffChanged(bool off);
    void onPrepareForSleep(bool active);
    void update();

private:
    friend class GammaOutput;

    void onOutputReady(GammaOutput *output);
    void onOutputFailed(GammaOutput *output);

    void acquireAll();
    void releaseAll();
    void acquireScreen(QScreen *screen);
    void applyAll(int kelvin, bool force);
    void scheduleNextUpdate(int phaseInt, int secondsUntilNext);
    void emitStateIfChanged();

    GammaControlManager *m_manager = nullptr;
    QHash<QScreen *, GammaOutput *> m_outputs;
    NightLightConfig m_config;

    bool m_previewActive = false;
    int m_previewTemp = nightlightconfig::max_temp;
    int m_currentTemp = nightlightconfig::max_temp;
    bool m_displaysOff = false;

    int m_lastEmittedTemp = -1;
    bool m_lastEmittedEnabled = false;
    bool m_lastEmittedSupported = false;

    QTimer m_scheduleTimer;
    QTimer m_previewTimer;
    QTimer m_wakeTimer;
};

#endif // NIGHTLIGHT_H
