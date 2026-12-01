// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef BRIGHTNESSSERVICE_H
#define BRIGHTNESSSERVICE_H

#include "brightnessconfig.h"

#include <QObject>
#include <QString>

#include <optional>

class QFileSystemWatcher;
class QSocketNotifier;
struct udev;
struct udev_monitor;

class BrightnessService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.brightness")

public:
    explicit BrightnessService(QObject *parent = nullptr);
    ~BrightnessService() override;

    void setup();

public slots:
    Q_SCRIPTABLE bool available() const { return m_available; }
    Q_SCRIPTABLE int brightness() const;
    Q_SCRIPTABLE QString deviceName() const { return m_deviceName; }
    Q_SCRIPTABLE void setBrightness(int percent);
    Q_SCRIPTABLE void brightnessUp();
    Q_SCRIPTABLE void brightnessDown();
    Q_SCRIPTABLE void stepBrightness(int deltaPercent);

signals:
    Q_SCRIPTABLE void brightnessChanged(int percent, bool available);

private slots:
    void onUdevEvent();
    void onPrepareForSleep(bool active);

private:
    bool isMockMode() const { return !m_overrideDir.isEmpty(); }
    QString devicePath() const;

    void resolveSessionPath();
    void setupWatcher();
    void updateMockWatcher();
    void rescanDevices();
    void syncFromSysfs();
    void applyRaw(quint32 raw);
    void sendLogindWrite(quint32 raw);
    void emitIfChanged();

    static int rawToPercent(quint32 raw, quint32 maxVal);
    static quint32 percentToRaw(int percent, quint32 maxVal);

    QString m_overrideDir;
    QString m_sysfsDir;
    QString m_sessionPath;

    bool m_available = false;
    QString m_deviceName;
    quint32 m_maxBrightness = 0;
    quint32 m_currentRaw = 0;

    bool m_writeInFlight = false;
    std::optional<quint32> m_pendingRaw;

    int m_lastEmittedPercent = -1;
    bool m_lastEmittedAvailable = false;

    struct udev *m_udev = nullptr;
    struct udev_monitor *m_udevMonitor = nullptr;
    QSocketNotifier *m_udevNotifier = nullptr;
    QFileSystemWatcher *m_mockWatcher = nullptr;
};

#endif // BRIGHTNESSSERVICE_H
