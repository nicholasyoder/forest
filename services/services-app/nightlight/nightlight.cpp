// SPDX-License-Identifier: LGPL-3.0-or-later

#include "nightlight.h"
#include "nightlightmath.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDebug>
#include <QGuiApplication>
#include <QScreen>
#include <QSettings>
#include <QTime>
#include <QWaylandClientExtension>
#include <QtGui/qscreen_platform.h>

#include <algorithm>
#include <cerrno>
#include <sys/mman.h>
#include <unistd.h>
#include <vector>

#include "qwayland-wlr-gamma-control-unstable-v1.h"

namespace {

constexpr int kTransitionTickMs = 5000;
constexpr int kMaxIdleCheckSecs = 60;
constexpr int kPreviewTimeoutMs = 5000;
constexpr int kWakeSettleMs = 250;

bool writeAll(int fd, const void *buf, size_t len) {
    const auto *p = static_cast<const char *>(buf);
    while (len > 0) {
        const ssize_t n = ::write(fd, p, len);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        p += n;
        len -= static_cast<size_t>(n);
    }
    return true;
}

} // namespace

class GammaControlManager : public QWaylandClientExtensionTemplate<GammaControlManager>,
                            public QtWayland::zwlr_gamma_control_manager_v1 {
public:
    GammaControlManager() : QWaylandClientExtensionTemplate<GammaControlManager>(1) { initialize(); }
    ~GammaControlManager() override {
        if (isActive())
            destroy();
    }
};

class GammaOutput : public QtWayland::zwlr_gamma_control_v1 {
public:
    GammaOutput(NightLight *owner, struct ::zwlr_gamma_control_v1 *obj, const QString &name)
        : QtWayland::zwlr_gamma_control_v1(obj), m_owner(owner), m_name(name) {}

    ~GammaOutput() override {
        if (object())
            destroy();
    }

    bool failed() const { return m_failed; }
    bool ready() const { return !m_failed && m_rampSize > 0 && object() != nullptr; }
    const QString &name() const { return m_name; }

    bool apply(int kelvin, bool force) {
        if (!ready())
            return false;
        if (!force && m_appliedTemp == kelvin)
            return true;

        std::vector<uint16_t> table(static_cast<size_t>(m_rampSize) * 3);
        nightlightmath::fillGammaTable(table.data(), m_rampSize, kelvin);

        const int fd = ::memfd_create("forest-gamma", MFD_CLOEXEC);
        if (fd < 0) {
            qWarning() << "NightLight: memfd_create failed:" << strerror(errno);
            return false;
        }

        const size_t bytes = table.size() * sizeof(uint16_t);
        const bool ok = writeAll(fd, table.data(), bytes) && ::lseek(fd, 0, SEEK_SET) == 0;
        if (ok) {
            set_gamma(fd);
            m_appliedTemp = kelvin;
        } else {
            qWarning() << "NightLight: failed to fill gamma memfd for" << m_name;
        }
        ::close(fd);
        return ok;
    }

protected:
    void zwlr_gamma_control_v1_gamma_size(uint32_t size) override {
        m_rampSize = size;
        m_owner->onOutputReady(this);
    }

    void zwlr_gamma_control_v1_failed() override {
        m_failed = true;
        if (object())
            destroy();
        m_owner->onOutputFailed(this);
    }

private:
    NightLight *m_owner = nullptr;
    QString m_name;
    uint32_t m_rampSize = 0;
    int m_appliedTemp = -1;
    bool m_failed = false;
};

NightLight::NightLight(QObject *parent) : QObject(parent) {
    m_scheduleTimer.setSingleShot(true);
    connect(&m_scheduleTimer, &QTimer::timeout, this, &NightLight::update);

    m_previewTimer.setSingleShot(true);
    m_previewTimer.setInterval(kPreviewTimeoutMs);
    connect(&m_previewTimer, &QTimer::timeout, this, &NightLight::stopPreview);

    // Give the compositor a moment to finish enabling outputs before re-committing gamma.
    m_wakeTimer.setSingleShot(true);
    m_wakeTimer.setInterval(kWakeSettleMs);
    connect(&m_wakeTimer, &QTimer::timeout, this, [this] {
        releaseAll();
        update();
    });
}

NightLight::~NightLight() {
    releaseAll();
}

void NightLight::setup() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QLatin1String(nightlightconfig::dbus_path), this,
            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)) {
        qCritical() << "Failed to register" << nightlightconfig::dbus_path
                    << "on DBus:" << bus.lastError().message();
    }

    m_manager = new GammaControlManager;
    m_manager->setParent(this);
    connect(m_manager, &QWaylandClientExtension::activeChanged, this, &NightLight::onManagerActiveChanged);

    connect(qGuiApp, &QGuiApplication::screenAdded, this, &NightLight::onScreenAdded);
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, &NightLight::onScreenRemoved);

    bus.connect(QStringLiteral("org.forest.DisplayPower"), QStringLiteral("/org/forest/DisplayPower"),
        QStringLiteral("org.forest.DisplayPower"), QStringLiteral("DisplaysOffChanged"),
        this, SLOT(onDisplaysOffChanged(bool)));
    QDBusConnection::systemBus().connect(QStringLiteral("org.freedesktop.login1"),
        QStringLiteral("/org/freedesktop/login1"), QStringLiteral("org.freedesktop.login1.Manager"),
        QStringLiteral("PrepareForSleep"), this, SLOT(onPrepareForSleep(bool)));

    m_config = NightLightConfig::load();
    update();

    QTimer::singleShot(5000, this, [this] {
        if (!m_manager->isActive())
            qWarning() << "NightLight: compositor lacks wlr-gamma-control-unstable-v1";
    });
}

bool NightLight::supported() const {
    if (!m_manager || !m_manager->isActive())
        return false;
    if (m_outputs.isEmpty())
        return true;
    for (GammaOutput *out : m_outputs)
        if (!out->failed())
            return true;
    return false;
}

void NightLight::reload() {
    m_config = NightLightConfig::load();
    // Retry any previously failed outputs on explicit reload.
    for (auto it = m_outputs.begin(); it != m_outputs.end();) {
        if (it.value()->failed()) {
            delete it.value();
            it = m_outputs.erase(it);
        } else {
            ++it;
        }
    }
    update();
}

void NightLight::toggle() {
    m_previewActive = false;
    m_previewTimer.stop();

    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Forest"));
    settings.beginGroup(QLatin1String(nightlightconfig::group));
    const bool next = !m_config.enabled;
    settings.setValue(QLatin1String(nightlightconfig::enabled), next);
    settings.sync();

    reload();
}

void NightLight::preview(int kelvin) {
    m_previewActive = true;
    m_previewTemp = std::clamp(kelvin, nightlightconfig::min_temp, nightlightconfig::max_temp);
    m_previewTimer.start();
    update();
}

void NightLight::stopPreview() {
    if (!m_previewActive)
        return;
    m_previewActive = false;
    m_previewTimer.stop();
    update();
}

void NightLight::onManagerActiveChanged() {
    if (!m_manager->isActive())
        releaseAll();
    update();
}

void NightLight::onScreenAdded(QScreen *screen) {
    if (!m_displaysOff && (m_previewActive || m_currentTemp < nightlightconfig::max_temp))
        acquireScreen(screen);
}

void NightLight::onScreenRemoved(QScreen *screen) {
    delete m_outputs.take(screen);
    emitStateIfChanged();
}

void NightLight::onDisplaysOffChanged(bool off) {
    if (off == m_displaysOff)
        return;
    m_displaysOff = off;
    if (!off && (m_previewActive || m_currentTemp < nightlightconfig::max_temp))
        m_wakeTimer.start();
}

void NightLight::onPrepareForSleep(bool active) {
    if (!active)
        m_wakeTimer.start();
}

void NightLight::onOutputReady(GammaOutput *output) {
    output->apply(m_currentTemp, true);
    emitStateIfChanged();
}

void NightLight::onOutputFailed(GammaOutput *output) {
    qWarning() << "NightLight: gamma control failed for" << output->name();
    emitStateIfChanged();
}

void NightLight::acquireScreen(QScreen *screen) {
    if (!m_manager || !m_manager->isActive() || !screen || m_outputs.contains(screen))
        return;
    auto *wlScreen = screen->nativeInterface<QNativeInterface::QWaylandScreen>();
    if (!wlScreen || !wlScreen->output())
        return;
    auto *ctrl = m_manager->get_gamma_control(wlScreen->output());
    if (!ctrl)
        return;
    m_outputs.insert(screen, new GammaOutput(this, ctrl, screen->name()));
}

void NightLight::acquireAll() {
    if (!m_manager || !m_manager->isActive())
        return;
    for (QScreen *screen : QGuiApplication::screens())
        acquireScreen(screen);
}

void NightLight::releaseAll() {
    qDeleteAll(m_outputs);
    m_outputs.clear();
}

void NightLight::applyAll(int kelvin, bool force) {
    for (GammaOutput *out : std::as_const(m_outputs))
        out->apply(kelvin, force);
}

void NightLight::update() {
    m_scheduleTimer.stop();

    int target = nightlightconfig::max_temp;
    nightlightmath::ScheduleState state;
    if (m_previewActive) {
        target = m_previewTemp;
    } else {
        state = nightlightmath::evaluateSchedule(m_config, QTime::currentTime());
        target = state.temperature;
    }

    m_currentTemp = target;

    if (!m_displaysOff && m_manager && m_manager->isActive()) {
        // Keep controls held during preview (even at 6500 K) so dragging stays flicker-free;
        // otherwise release at 6500 K so hardware restores default LUTs and other tools aren't blocked.
        if (m_previewActive || target < nightlightconfig::max_temp) {
            acquireAll();
            applyAll(target, false);
        } else {
            releaseAll();
        }
    }

    if (!m_previewActive)
        scheduleNextUpdate(static_cast<int>(state.phase), state.secondsUntilNextChange);

    emitStateIfChanged();
}

void NightLight::scheduleNextUpdate(int phaseInt, int secondsUntilNext) {
    const auto phase = static_cast<nightlightmath::Phase>(phaseInt);
    if (phase == nightlightmath::Phase::Off || phase == nightlightmath::Phase::AlwaysOn)
        return;

    if (phase == nightlightmath::Phase::TransitionToNight || phase == nightlightmath::Phase::TransitionToDay) {
        m_scheduleTimer.start(kTransitionTickMs);
        return;
    }

    if (secondsUntilNext > 0) {
        const int waitSecs = std::min(secondsUntilNext, kMaxIdleCheckSecs);
        m_scheduleTimer.start(std::max(1, waitSecs) * 1000);
    }
}

void NightLight::emitStateIfChanged() {
    const bool sup = supported();
    if (m_currentTemp == m_lastEmittedTemp && m_config.enabled == m_lastEmittedEnabled && sup == m_lastEmittedSupported)
        return;
    m_lastEmittedTemp = m_currentTemp;
    m_lastEmittedEnabled = m_config.enabled;
    m_lastEmittedSupported = sup;
    emit stateChanged(m_currentTemp, m_config.enabled, sup);
}
