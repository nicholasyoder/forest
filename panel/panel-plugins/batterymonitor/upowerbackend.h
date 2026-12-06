// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef UPOWERBACKEND_H
#define UPOWERBACKEND_H

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantMap>

class QDBusServiceWatcher;

struct BatteryInfo {
    // UPower.Device Type values (subset used for classification/icons).
    enum Type : quint32 {
        TypeUnknown = 0,
        TypeLinePower = 1,
        TypeBattery = 2,
        TypeUps = 3,
        TypeMonitor = 4,
        TypeMouse = 5,
        TypeKeyboard = 6,
        TypePda = 7,
        TypePhone = 8,
        TypeMediaPlayer = 9,
        TypeTablet = 10,
        TypeComputer = 11,
        TypeGamingInput = 12,
        TypePen = 13,
        TypeTouchpad = 14,
        TypeModem = 15,
        TypeNetwork = 16,
        TypeHeadset = 17,
        TypeSpeakers = 18,
        TypeHeadphones = 19,
        TypeVideo = 20,
        TypeOtherAudio = 21,
        TypeRemoteControl = 22,
        TypePrinter = 23,
        TypeScanner = 24,
        TypeCamera = 25,
        TypeWearing = 26,
        TypeToy = 27,
        TypeBluetoothGeneric = 28
    };

    enum State : quint32 {
        StateUnknown = 0,
        StateCharging = 1,
        StateDischarging = 2,
        StateEmpty = 3,
        StateFullyCharged = 4,
        StatePendingCharge = 5,
        StatePendingDischarge = 6
    };

    enum WarningLevel : quint32 {
        WarningUnknown = 0,
        WarningNone = 1,
        WarningDischarging = 2,
        WarningLow = 3,
        WarningCritical = 4,
        WarningAction = 5
    };

    enum CoarseLevel : quint32 {
        CoarseUnknown = 0,
        CoarseNone = 1,
        CoarseLow = 3,
        CoarseCritical = 4,
        CoarseNormal = 6,
        CoarseHigh = 7,
        CoarseFull = 8
    };

    QString path;
    QString nativePath;
    QString model;
    QString vendor;
    QString serial;
    QString iconName;
    quint32 type = TypeUnknown;
    quint32 state = StateUnknown;
    quint32 warningLevel = WarningNone;
    quint32 batteryLevel = CoarseNone;
    double percentage = 0.0;
    qint64 timeToEmpty = 0;
    qint64 timeToFull = 0;
    bool isPresent = false;
    bool powerSupply = false;
    bool isRechargeable = false;
    bool valid = false;

    bool isCoarse() const;
    double effectivePercentage() const;
    bool isSystemBattery() const;
    bool isPeripheralBattery() const;
    bool isCharging() const;
    bool isDischarging() const;
    bool isFullyCharged() const;
    QString stableId() const;
    QString displayName(int systemIndex = 0, int systemCount = 1) const;
    QString levelText() const;
    QString statusText() const;
    QStringList deviceIconCandidates() const;
    QStringList batteryIconCandidates() const;
};

class UPowerBackend : public QObject {
    Q_OBJECT

public:
    explicit UPowerBackend(QObject *parent = nullptr,
                           const QDBusConnection &bus = QDBusConnection::systemBus());
    ~UPowerBackend() override;

    void start();

    bool hasSystemBattery() const;
    const BatteryInfo &displayDevice() const { return m_displayDevice; }
    QList<BatteryInfo> systemBatteries() const;
    QList<BatteryInfo> peripheralBatteries() const;

signals:
    void changed();

private slots:
    void onDeviceAdded(const QDBusObjectPath &path);
    void onDeviceRemoved(const QDBusObjectPath &path);
    void onPropertiesChanged(const QDBusMessage &msg);

private:
    void refreshAll();
    void fetchDevice(const QString &path, bool isDisplayDevice);
    bool applyProperties(BatteryInfo &info, const QVariantMap &props);

    QDBusConnection m_bus;
    QDBusServiceWatcher *m_watcher = nullptr;
    BatteryInfo m_displayDevice;
    QHash<QString, BatteryInfo> m_devices;
    quint64 m_generation = 0;
    bool m_started = false;
};

#endif // UPOWERBACKEND_H
