// SPDX-License-Identifier: LGPL-3.0-or-later

#include "upowerbackend.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QtMath>

#include <algorithm>

namespace {

constexpr const char *kUPowerService = "org.freedesktop.UPower";
constexpr const char *kUPowerPath = "/org/freedesktop/UPower";
constexpr const char *kUPowerIface = "org.freedesktop.UPower";
constexpr const char *kUPowerDeviceIface = "org.freedesktop.UPower.Device";
constexpr const char *kDisplayDevicePath = "/org/freedesktop/UPower/devices/DisplayDevice";
constexpr const char *kPropsIface = "org.freedesktop.DBus.Properties";

QString typeFallbackName(quint32 type) {
    switch (type) {
    case BatteryInfo::TypeBattery: return QCoreApplication::translate("BatteryInfo", "Battery");
    case BatteryInfo::TypeUps: return QCoreApplication::translate("BatteryInfo", "UPS");
    case BatteryInfo::TypeMouse: return QCoreApplication::translate("BatteryInfo", "Mouse");
    case BatteryInfo::TypeKeyboard: return QCoreApplication::translate("BatteryInfo", "Keyboard");
    case BatteryInfo::TypePhone: return QCoreApplication::translate("BatteryInfo", "Phone");
    case BatteryInfo::TypeTablet: return QCoreApplication::translate("BatteryInfo", "Tablet");
    case BatteryInfo::TypeGamingInput: return QCoreApplication::translate("BatteryInfo", "Controller");
    case BatteryInfo::TypePen: return QCoreApplication::translate("BatteryInfo", "Stylus");
    case BatteryInfo::TypeTouchpad: return QCoreApplication::translate("BatteryInfo", "Touchpad");
    case BatteryInfo::TypeHeadset: return QCoreApplication::translate("BatteryInfo", "Headset");
    case BatteryInfo::TypeHeadphones: return QCoreApplication::translate("BatteryInfo", "Headphones");
    case BatteryInfo::TypeSpeakers: return QCoreApplication::translate("BatteryInfo", "Speakers");
    case BatteryInfo::TypeMediaPlayer: return QCoreApplication::translate("BatteryInfo", "Media Player");
    case BatteryInfo::TypeCamera: return QCoreApplication::translate("BatteryInfo", "Camera");
    case BatteryInfo::TypeRemoteControl: return QCoreApplication::translate("BatteryInfo", "Remote");
    default: return QCoreApplication::translate("BatteryInfo", "Device");
    }
}

QString formatDuration(qint64 seconds) {
    if (seconds < 60)
        return {};
    const qint64 totalMin = (seconds + 30) / 60;
    const qint64 hours = totalMin / 60;
    const qint64 mins = totalMin % 60;
    if (hours > 0 && mins > 0)
        return QCoreApplication::translate("BatteryInfo", "%1h %2m").arg(hours).arg(mins);
    if (hours > 0)
        return QCoreApplication::translate("BatteryInfo", "%1h").arg(hours);
    return QCoreApplication::translate("BatteryInfo", "%1m").arg(mins);
}

} // namespace

bool BatteryInfo::isCoarse() const {
    return batteryLevel != CoarseNone && batteryLevel != CoarseUnknown;
}

double BatteryInfo::effectivePercentage() const {
    if (!isCoarse())
        return qBound(0.0, percentage, 100.0);
    switch (batteryLevel) {
    case CoarseCritical: return 5.0;
    case CoarseLow: return 15.0;
    case CoarseNormal: return 55.0;
    case CoarseHigh: return 80.0;
    case CoarseFull: return 100.0;
    default: return qBound(0.0, percentage, 100.0);
    }
}

bool BatteryInfo::isSystemBattery() const {
    return valid && isPresent && powerSupply && (type == TypeBattery || type == TypeUps);
}

bool BatteryInfo::isPeripheralBattery() const {
    if (!valid || powerSupply)
        return false;
    if (type == TypeUnknown || type == TypeLinePower)
        return false;
    // UPower only guarantees IsPresent for battery/UPS bays; Bluetooth headsets
    // often report IsPresent=false while exposing a valid charge level or state.
    if (!isPresent) {
        if (type == TypeBattery || type == TypeUps)
            return false;
        return isCoarse() || percentage > 0.0 || state != StateUnknown;
    }
    return isRechargeable || isCoarse() || percentage > 0.0 || state != StateUnknown;
}

QString BatteryInfo::stableId() const {
    const QString s = serial.trimmed();
    if (!s.isEmpty())
        return QStringLiteral("serial:%1:%2").arg(vendor.trimmed(), s);
    const QString np = nativePath.trimmed();
    if (!np.isEmpty())
        return QStringLiteral("native:%1").arg(np);
    return QStringLiteral("path:%1").arg(path);
}

bool BatteryInfo::isCharging() const {
    return state == StateCharging;
}

bool BatteryInfo::isDischarging() const {
    return state == StateDischarging || state == StateEmpty;
}

bool BatteryInfo::isFullyCharged() const {
    return state == StateFullyCharged;
}

QString BatteryInfo::displayName(int systemIndex, int systemCount) const {
    // Internal laptop batteries expose OEM part numbers in Model; prefer "Battery".
    if (type == TypeBattery && powerSupply) {
        return systemCount > 1
            ? QCoreApplication::translate("BatteryInfo", "Battery %1").arg(systemIndex + 1)
            : QCoreApplication::translate("BatteryInfo", "Battery");
    }
    if (!model.trimmed().isEmpty())
        return model.trimmed();
    if (!vendor.trimmed().isEmpty())
        return QStringLiteral("%1 %2").arg(vendor.trimmed(), typeFallbackName(type));
    return typeFallbackName(type);
}

QString BatteryInfo::levelText() const {
    if (isCoarse()) {
        switch (batteryLevel) {
        case CoarseCritical: return QCoreApplication::translate("BatteryInfo", "Critical");
        case CoarseLow: return QCoreApplication::translate("BatteryInfo", "Low");
        case CoarseNormal: return QCoreApplication::translate("BatteryInfo", "Normal");
        case CoarseHigh: return QCoreApplication::translate("BatteryInfo", "High");
        case CoarseFull: return QCoreApplication::translate("BatteryInfo", "Full");
        default: break;
        }
    }
    return QStringLiteral("%1%").arg(qBound(0, qRound(percentage), 100));
}

QString BatteryInfo::statusText() const {
    switch (state) {
    case StateCharging: {
        const QString dur = formatDuration(timeToFull);
        return dur.isEmpty()
            ? QCoreApplication::translate("BatteryInfo", "Charging")
            : QCoreApplication::translate("BatteryInfo", "Charging · %1 until full").arg(dur);
    }
    case StateDischarging: {
        const QString dur = formatDuration(timeToEmpty);
        return dur.isEmpty()
            ? QCoreApplication::translate("BatteryInfo", "Discharging")
            : QCoreApplication::translate("BatteryInfo", "Discharging · %1 left").arg(dur);
    }
    case StateFullyCharged:
        return QCoreApplication::translate("BatteryInfo", "Fully charged");
    case StateEmpty:
        return QCoreApplication::translate("BatteryInfo", "Empty");
    case StatePendingCharge:
        return QCoreApplication::translate("BatteryInfo", "Not charging");
    case StatePendingDischarge:
        return QCoreApplication::translate("BatteryInfo", "Discharging");
    default:
        return {};
    }
}

QStringList BatteryInfo::deviceIconCandidates() const {
    if (powerSupply && (type == TypeBattery || type == TypeUps))
        return batteryIconCandidates();

    QStringList names;
    switch (type) {
    case TypeMouse:
        names << QStringLiteral("input-mouse");
        break;
    case TypeKeyboard:
        names << QStringLiteral("input-keyboard");
        break;
    case TypeTouchpad:
        names << QStringLiteral("input-touchpad") << QStringLiteral("input-mouse");
        break;
    case TypeGamingInput:
        names << QStringLiteral("input-gaming");
        break;
    case TypePen:
        names << QStringLiteral("input-tablet");
        break;
    case TypeHeadset:
        names << QStringLiteral("audio-headset") << QStringLiteral("audio-headphones");
        break;
    case TypeHeadphones:
        names << QStringLiteral("audio-headphones") << QStringLiteral("audio-headset");
        break;
    case TypeSpeakers:
    case TypeOtherAudio:
        names << QStringLiteral("audio-speakers");
        break;
    case TypePhone:
        names << QStringLiteral("phone");
        break;
    case TypeTablet:
        names << QStringLiteral("tablet") << QStringLiteral("input-tablet");
        break;
    case TypeCamera:
        names << QStringLiteral("camera-photo");
        break;
    case TypePrinter:
        names << QStringLiteral("printer");
        break;
    default:
        break;
    }
    names << QStringLiteral("battery");

    QStringList out;
    for (const QString &name : std::as_const(names))
        out << name << name + QStringLiteral("-symbolic");
    return out;
}

QStringList BatteryInfo::batteryIconCandidates() const {
    const double frac = effectivePercentage() / 100.0;
    const int level = qBound(0, qRound(frac * 10.0), 10) * 10;
    const bool charging = isCharging();
    const bool charged = isFullyCharged();
    const QString suffix = charging ? QStringLiteral("-charging") : QString();

    QStringList names;
    if (charged)
        names << QStringLiteral("battery-%1-charged").arg(level, 3, 10, QChar('0'));
    names << QStringLiteral("battery-%1%2").arg(level, 3, 10, QChar('0')).arg(suffix);

    if (charged)
        names << QStringLiteral("battery-level-%1-charged").arg(level);
    names << QStringLiteral("battery-level-%1%2").arg(level).arg(suffix);

    const QString word = frac < 0.1 ? QStringLiteral("caution")
                       : frac < 0.2 ? QStringLiteral("low")
                       : frac < 0.8 ? QStringLiteral("good")
                                    : QStringLiteral("full");
    if (charged)
        names << QStringLiteral("battery-full-charged");
    names << QStringLiteral("battery-") + word + suffix;

    // Fallback to UPower's IconName only after computed candidates, since UPower
    // reports coarse devices inconsistently (e.g. battery-low-symbolic for Normal).
    if (!iconName.isEmpty()) {
        if (iconName.endsWith(QStringLiteral("-symbolic")))
            names << iconName.chopped(9);
        names << iconName;
    }
    names << QStringLiteral("battery");

    QStringList out;
    for (const QString &name : std::as_const(names)) {
        if (!out.contains(name))
            out << name;
        if (!name.endsWith(QStringLiteral("-symbolic"))) {
            const QString sym = name + QStringLiteral("-symbolic");
            if (!out.contains(sym))
                out << sym;
        }
    }
    return out;
}

UPowerBackend::UPowerBackend(QObject *parent, const QDBusConnection &bus)
    : QObject(parent), m_bus(bus) {}

UPowerBackend::~UPowerBackend() {
    if (!m_started)
        return;
    m_bus.disconnect(QLatin1String(kUPowerService), QLatin1String(kUPowerPath),
                     QLatin1String(kUPowerIface), QStringLiteral("DeviceAdded"),
                     this, SLOT(onDeviceAdded(QDBusObjectPath)));
    m_bus.disconnect(QLatin1String(kUPowerService), QLatin1String(kUPowerPath),
                     QLatin1String(kUPowerIface), QStringLiteral("DeviceRemoved"),
                     this, SLOT(onDeviceRemoved(QDBusObjectPath)));
    m_bus.disconnect(QLatin1String(kUPowerService), QString(),
                     QLatin1String(kPropsIface), QStringLiteral("PropertiesChanged"),
                     this, SLOT(onPropertiesChanged(QDBusMessage)));
}

void UPowerBackend::start() {
    if (m_started)
        return;
    m_started = true;

    m_bus.connect(QLatin1String(kUPowerService), QLatin1String(kUPowerPath),
                  QLatin1String(kUPowerIface), QStringLiteral("DeviceAdded"),
                  this, SLOT(onDeviceAdded(QDBusObjectPath)));
    m_bus.connect(QLatin1String(kUPowerService), QLatin1String(kUPowerPath),
                  QLatin1String(kUPowerIface), QStringLiteral("DeviceRemoved"),
                  this, SLOT(onDeviceRemoved(QDBusObjectPath)));
    m_bus.connect(QLatin1String(kUPowerService), QString(),
                  QLatin1String(kPropsIface), QStringLiteral("PropertiesChanged"),
                  this, SLOT(onPropertiesChanged(QDBusMessage)));

    m_watcher = new QDBusServiceWatcher(
        QLatin1String(kUPowerService), m_bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged,
            this, [this](const QString &, const QString &, const QString &newOwner) {
        if (newOwner.isEmpty()) {
            ++m_generation;
            m_displayDevice = {};
            m_devices.clear();
            emit changed();
        } else {
            refreshAll();
        }
    });

    refreshAll();
}

bool UPowerBackend::hasSystemBattery() const {
    if (m_displayDevice.isSystemBattery())
        return true;
    for (auto it = m_devices.constBegin(); it != m_devices.constEnd(); ++it) {
        if (it.value().isSystemBattery())
            return true;
    }
    return false;
}

QList<BatteryInfo> UPowerBackend::systemBatteries() const {
    QList<BatteryInfo> list;
    for (auto it = m_devices.constBegin(); it != m_devices.constEnd(); ++it) {
        if (it.value().isSystemBattery())
            list.append(it.value());
    }
    std::sort(list.begin(), list.end(), [](const BatteryInfo &a, const BatteryInfo &b) {
        return a.path < b.path;
    });
    if (list.isEmpty() && m_displayDevice.isSystemBattery())
        list.append(m_displayDevice);
    return list;
}

QList<BatteryInfo> UPowerBackend::peripheralBatteries() const {
    QList<BatteryInfo> list;
    for (auto it = m_devices.constBegin(); it != m_devices.constEnd(); ++it) {
        if (it.value().isPeripheralBattery())
            list.append(it.value());
    }
    std::sort(list.begin(), list.end(), [](const BatteryInfo &a, const BatteryInfo &b) {
        const QString na = a.displayName();
        const QString nb = b.displayName();
        if (na != nb)
            return na.compare(nb, Qt::CaseInsensitive) < 0;
        return a.path < b.path;
    });
    return list;
}

void UPowerBackend::refreshAll() {
    const quint64 gen = ++m_generation;
    m_displayDevice = {};
    m_devices.clear();

    fetchDevice(QLatin1String(kDisplayDevicePath), true);

    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(kUPowerService), QLatin1String(kUPowerPath),
        QLatin1String(kUPowerIface), QStringLiteral("EnumerateDevices"));
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, gen](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QList<QDBusObjectPath>> reply = *w;
        w->deleteLater();
        if (gen != m_generation || !reply.isValid())
            return;
        for (const QDBusObjectPath &obj : reply.value()) {
            const QString p = obj.path();
            if (p != QLatin1String(kDisplayDevicePath))
                fetchDevice(p, false);
        }
    });
}

void UPowerBackend::fetchDevice(const QString &path, bool isDisplayDevice) {
    const quint64 gen = m_generation;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        QLatin1String(kUPowerService), path,
        QLatin1String(kPropsIface), QStringLiteral("GetAll"));
    msg << QLatin1String(kUPowerDeviceIface);

    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, gen, path, isDisplayDevice](QDBusPendingCallWatcher *w) {
        QDBusPendingReply<QVariantMap> reply = *w;
        w->deleteLater();
        if (gen != m_generation || !reply.isValid())
            return;

        BatteryInfo &target = isDisplayDevice ? m_displayDevice : m_devices[path];
        target.path = path;
        target.valid = true;
        applyProperties(target, reply.value());
        emit changed();
    });
}

bool UPowerBackend::applyProperties(BatteryInfo &info, const QVariantMap &props) {
    bool modified = false;
    auto update = [&](const char *key, auto &field) {
        auto it = props.constFind(QLatin1String(key));
        if (it == props.constEnd())
            return;
        const auto val = it.value().value<std::decay_t<decltype(field)>>();
        if (field != val) {
            field = val;
            modified = true;
        }
    };

    update("NativePath", info.nativePath);
    update("Model", info.model);
    update("Vendor", info.vendor);
    update("Serial", info.serial);
    update("IconName", info.iconName);
    update("Type", info.type);
    update("State", info.state);
    update("WarningLevel", info.warningLevel);
    update("BatteryLevel", info.batteryLevel);
    update("Percentage", info.percentage);
    update("TimeToEmpty", info.timeToEmpty);
    update("TimeToFull", info.timeToFull);
    update("IsPresent", info.isPresent);
    update("PowerSupply", info.powerSupply);
    update("IsRechargeable", info.isRechargeable);
    return modified;
}

void UPowerBackend::onDeviceAdded(const QDBusObjectPath &path) {
    const QString p = path.path();
    if (!p.isEmpty() && p != QLatin1String(kDisplayDevicePath))
        fetchDevice(p, false);
}

void UPowerBackend::onDeviceRemoved(const QDBusObjectPath &path) {
    if (m_devices.remove(path.path()) > 0)
        emit changed();
}

void UPowerBackend::onPropertiesChanged(const QDBusMessage &msg) {
    if (msg.arguments().size() < 2)
        return;
    if (msg.arguments().at(0).toString() != QLatin1String(kUPowerDeviceIface))
        return;

    const QString path = msg.path();
    const bool isDisplay = (path == QLatin1String(kDisplayDevicePath));

    QVariantMap changedProps;
    msg.arguments().at(1).value<QDBusArgument>() >> changedProps;

    QStringList invalidated;
    if (msg.arguments().size() >= 3)
        invalidated = msg.arguments().at(2).toStringList();

    if (!isDisplay && !m_devices.contains(path)) {
        fetchDevice(path, false);
        return;
    }

    BatteryInfo &target = isDisplay ? m_displayDevice : m_devices[path];
    if (!target.valid) {
        fetchDevice(path, isDisplay);
        return;
    }

    const bool mod = applyProperties(target, changedProps);
    if (!invalidated.isEmpty())
        fetchDevice(path, isDisplay);
    else if (mod)
        emit changed();
}
