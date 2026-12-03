// SPDX-License-Identifier: LGPL-3.0-or-later

#include "brightnessservice.h"
#include "forestbus.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QSocketNotifier>
#include <QtMath>

#include <libudev.h>

namespace {

const QString kLogin1Service = QStringLiteral("org.freedesktop.login1");
const QString kLogin1ManagerPath = QStringLiteral("/org/freedesktop/login1");
const QString kLogin1ManagerIface = QStringLiteral("org.freedesktop.login1.Manager");
const QString kLogin1SessionIface = QStringLiteral("org.freedesktop.login1.Session");
const QString kDefaultSessionPath = QStringLiteral("/org/freedesktop/login1/session/auto");

QString readTrimmedFile(const QString &path, bool *ok = nullptr) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (ok) *ok = false;
        return QString();
    }
    if (ok) *ok = true;
    return QString::fromLatin1(f.readAll()).trimmed();
}

std::optional<quint32> readUintFile(const QString &path) {
    bool fileOk = false;
    const QString text = readTrimmedFile(path, &fileOk);
    if (!fileOk) return std::nullopt;
    bool numOk = false;
    const quint32 val = text.toUInt(&numOk);
    return numOk ? std::optional<quint32>(val) : std::nullopt;
}

int typePriority(const QString &type) {
    if (type == QLatin1String("firmware")) return 0;
    if (type == QLatin1String("platform")) return 1;
    if (type == QLatin1String("raw")) return 2;
    return 3;
}

bool isDisconnectedConnector(const QString &devDir) {
    bool ok = false;
    const QString status = readTrimmedFile(devDir + QStringLiteral("/device/status"), &ok);
    if (ok && status != QLatin1String("connected"))
        return true;
    const QString enabled = readTrimmedFile(devDir + QStringLiteral("/device/enabled"), &ok);
    if (ok && enabled == QLatin1String("disabled"))
        return true;
    return false;
}

} // namespace

BrightnessService::BrightnessService(QObject *parent)
    : QObject(parent)
    , m_overrideDir(qEnvironmentVariable("FOREST_BACKLIGHT_DIR"))
    , m_sysfsDir(m_overrideDir.isEmpty() ? QStringLiteral("/sys/class/backlight") : m_overrideDir)
    , m_sessionPath(kDefaultSessionPath) {}

BrightnessService::~BrightnessService() {
    delete m_udevNotifier;
    m_udevNotifier = nullptr;
    if (m_udevMonitor) {
        udev_monitor_unref(m_udevMonitor);
        m_udevMonitor = nullptr;
    }
    if (m_udev) {
        udev_unref(m_udev);
        m_udev = nullptr;
    }
}

void BrightnessService::setup() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QLatin1String(forestbus::brightness.path), this,
                            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)) {
        qCritical() << "Failed to register" << forestbus::brightness.path
                    << "on DBus:" << bus.lastError().message();
    }

    if (!isMockMode()) {
        resolveSessionPath();
        QDBusConnection::systemBus().connect(
            kLogin1Service, kLogin1ManagerPath, kLogin1ManagerIface,
            QStringLiteral("PrepareForSleep"), this, SLOT(onPrepareForSleep(bool)));
    }

    rescanDevices();
    setupWatcher();
}

void BrightnessService::resolveSessionPath() {
    const QByteArray sessionId = qgetenv("XDG_SESSION_ID");
    if (sessionId.isEmpty())
        return;

    QDBusMessage call = QDBusMessage::createMethodCall(
        kLogin1Service, kLogin1ManagerPath, kLogin1ManagerIface, QStringLiteral("GetSession"));
    call << QString::fromLocal8Bit(sessionId);
    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        QDBusPendingReply<QDBusObjectPath> reply = *w;
        if (reply.isValid() && !reply.value().path().isEmpty())
            m_sessionPath = reply.value().path();
        else
            qWarning() << "brightness: GetSession failed, using session/auto:" << reply.error().message();
    });
}

void BrightnessService::setupWatcher() {
    if (isMockMode()) {
        m_mockWatcher = new QFileSystemWatcher(this);
        connect(m_mockWatcher, &QFileSystemWatcher::directoryChanged, this, [this] {
            rescanDevices();
        });
        connect(m_mockWatcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &) {
            syncFromSysfs();
            updateMockWatcher();
        });
        updateMockWatcher();
        return;
    }

    m_udev = udev_new();
    if (!m_udev) {
        qWarning() << "brightness: udev_new failed";
        return;
    }
    m_udevMonitor = udev_monitor_new_from_netlink(m_udev, "udev");
    if (!m_udevMonitor) {
        qWarning() << "brightness: udev_monitor_new_from_netlink failed";
        return;
    }
    udev_monitor_filter_add_match_subsystem_devtype(m_udevMonitor, "backlight", nullptr);
    if (udev_monitor_enable_receiving(m_udevMonitor) < 0) {
        qWarning() << "brightness: udev_monitor_enable_receiving failed";
        return;
    }
    const int fd = udev_monitor_get_fd(m_udevMonitor);
    if (fd >= 0) {
        m_udevNotifier = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(m_udevNotifier, &QSocketNotifier::activated, this, &BrightnessService::onUdevEvent);
    }
}

void BrightnessService::updateMockWatcher() {
    if (!m_mockWatcher)
        return;
    if (!m_mockWatcher->directories().isEmpty())
        m_mockWatcher->removePaths(m_mockWatcher->directories());
    if (!m_mockWatcher->files().isEmpty())
        m_mockWatcher->removePaths(m_mockWatcher->files());
    if (QDir(m_sysfsDir).exists())
        m_mockWatcher->addPath(m_sysfsDir);
    if (m_available) {
        const QString brightnessFile = devicePath() + QStringLiteral("/brightness");
        if (QFile::exists(brightnessFile))
            m_mockWatcher->addPath(brightnessFile);
    }
}

void BrightnessService::onUdevEvent() {
    if (!m_udevMonitor)
        return;

    bool needRescan = false;
    bool needSync = false;
    while (struct udev_device *dev = udev_monitor_receive_device(m_udevMonitor)) {
        const QByteArray action = udev_device_get_action(dev);
        const QString name = QString::fromLocal8Bit(udev_device_get_sysname(dev));
        if (action == "add" || action == "remove")
            needRescan = true;
        else if (action == "change" && name == m_deviceName)
            needSync = true;
        udev_device_unref(dev);
    }

    if (needRescan)
        rescanDevices();
    else if (needSync && !m_writeInFlight && !m_pendingRaw.has_value())
        syncFromSysfs();
}

void BrightnessService::onPrepareForSleep(bool active) {
    if (!active && !m_writeInFlight && !m_pendingRaw.has_value())
        syncFromSysfs();
}

QString BrightnessService::devicePath() const {
    return m_sysfsDir + QLatin1Char('/') + m_deviceName;
}

void BrightnessService::rescanDevices() {
    struct Candidate {
        QString name;
        quint32 maxVal = 0;
        quint32 curVal = 0;
        int priority = 3;
        bool disconnected = false;
    };

    std::optional<Candidate> best;
    const QDir dir(m_sysfsDir);
    const QStringList entries = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QString &name : entries) {
        const QString path = m_sysfsDir + QLatin1Char('/') + name;
        const auto maxVal = readUintFile(path + QStringLiteral("/max_brightness"));
        if (!maxVal || *maxVal == 0)
            continue;
        auto curVal = readUintFile(path + QStringLiteral("/brightness"));
        if (!curVal)
            curVal = readUintFile(path + QStringLiteral("/actual_brightness"));
        if (!curVal)
            continue;

        Candidate c;
        c.name = name;
        c.maxVal = *maxVal;
        c.curVal = qMin(*curVal, *maxVal);
        c.priority = typePriority(readTrimmedFile(path + QStringLiteral("/type")));
        c.disconnected = isDisconnectedConnector(path);

        if (!best
            || (c.disconnected != best->disconnected && !c.disconnected)
            || (c.disconnected == best->disconnected && c.priority < best->priority)) {
            best = std::move(c);
        }
    }

    const QString prevDevice = m_deviceName;
    if (best) {
        m_available = true;
        m_deviceName = best->name;
        m_maxBrightness = best->maxVal;
        m_currentRaw = best->curVal;
    } else {
        m_available = false;
        m_deviceName.clear();
        m_maxBrightness = 0;
        m_currentRaw = 0;
    }

    if (m_deviceName != prevDevice)
        m_pendingRaw.reset();

    if (isMockMode())
        updateMockWatcher();

    emitIfChanged();
}

void BrightnessService::syncFromSysfs() {
    if (!m_available)
        return;

    auto curVal = readUintFile(devicePath() + QStringLiteral("/brightness"));
    if (!curVal)
        curVal = readUintFile(devicePath() + QStringLiteral("/actual_brightness"));
    if (!curVal) {
        rescanDevices();
        return;
    }

    m_currentRaw = qMin(*curVal, m_maxBrightness);
    emitIfChanged();
}

int BrightnessService::brightness() const {
    if (!m_available)
        return 0;
    return rawToPercent(m_currentRaw, m_maxBrightness);
}

void BrightnessService::setBrightness(int percent) {
    if (!m_available)
        return;
    applyRaw(percentToRaw(percent, m_maxBrightness));
}

void BrightnessService::brightnessUp() {
    stepBrightness(brightnessconfig::step_percent);
}

void BrightnessService::brightnessDown() {
    stepBrightness(-brightnessconfig::step_percent);
}

void BrightnessService::stepBrightness(int deltaPercent) {
    if (!m_available || deltaPercent == 0)
        return;

    const int curPct = brightness();
    const int targetPct = qBound(brightnessconfig::min_percent, curPct + deltaPercent, brightnessconfig::max_percent);
    const quint32 minRaw = percentToRaw(brightnessconfig::min_percent, m_maxBrightness);
    quint32 targetRaw = percentToRaw(targetPct, m_maxBrightness);

    // Guarantee at least one hardware step on coarse backlights (e.g. max_brightness < 20).
    if (deltaPercent > 0 && targetRaw <= m_currentRaw && m_currentRaw < m_maxBrightness)
        targetRaw = m_currentRaw + 1;
    else if (deltaPercent < 0 && targetRaw >= m_currentRaw && m_currentRaw > minRaw)
        targetRaw = m_currentRaw - 1;

    applyRaw(targetRaw);
}

void BrightnessService::applyRaw(quint32 raw) {
    if (!m_available)
        return;
    raw = qBound(quint32(1), raw, m_maxBrightness);
    m_currentRaw = raw;
    emitIfChanged();

    if (isMockMode()) {
        QFile f(devicePath() + QStringLiteral("/brightness"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            f.write(QByteArray::number(raw) + '\n');
        } else {
            qWarning() << "brightness: failed to write mock brightness file:" << f.errorString();
            syncFromSysfs();
        }
        return;
    }

    // Coalesce rapid repeats / drags so only the latest target is queued.
    if (m_writeInFlight) {
        m_pendingRaw = raw;
        return;
    }
    sendLogindWrite(raw);
}

void BrightnessService::sendLogindWrite(quint32 raw) {
    m_writeInFlight = true;
    const QString targetDevice = m_deviceName;
    QDBusMessage msg = QDBusMessage::createMethodCall(
        kLogin1Service, m_sessionPath, kLogin1SessionIface, QStringLiteral("SetBrightness"));
    msg << QStringLiteral("backlight") << targetDevice << raw;

    auto *watcher = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(msg), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, targetDevice](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        m_writeInFlight = false;

        if (m_pendingRaw.has_value() && m_available && m_deviceName == targetDevice) {
            const quint32 next = *m_pendingRaw;
            m_pendingRaw.reset();
            sendLogindWrite(next);
            return;
        }
        m_pendingRaw.reset();

        if (w->isError())
            qWarning() << "brightness: SetBrightness failed:" << w->error().message();
        syncFromSysfs();
    });
}

void BrightnessService::emitIfChanged() {
    const int pct = brightness();
    if (pct == m_lastEmittedPercent && m_available == m_lastEmittedAvailable)
        return;
    m_lastEmittedPercent = pct;
    m_lastEmittedAvailable = m_available;
    emit brightnessChanged(pct, m_available);
}

int BrightnessService::rawToPercent(quint32 raw, quint32 maxVal) {
    if (maxVal == 0 || raw == 0)
        return 0;
    const int pct = qRound(double(qMin(raw, maxVal)) * 100.0 / double(maxVal));
    return qBound(1, pct, 100);
}

quint32 BrightnessService::percentToRaw(int percent, quint32 maxVal) {
    if (maxVal == 0)
        return 0;
    const int clamped = qBound(brightnessconfig::min_percent, percent, brightnessconfig::max_percent);
    const quint32 raw = static_cast<quint32>(qRound(double(clamped) * double(maxVal) / 100.0));
    return qBound(quint32(1), raw, maxVal);
}
