// SPDX-License-Identifier: LGPL-3.0-or-later

#include "volumeservice.h"
#include "forestbus.h"
#include "audiodevice.h"
#include "audioengine.h"
#include "pulseaudioengine.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDebug>
#include <QSettings>

namespace {

QList<volume::VolumeDevice> snapshotDevices(const QList<AudioDevice *> &devices, const AudioDevice *defaultDev) {
    QList<volume::VolumeDevice> out;
    out.reserve(devices.size());
    for (AudioDevice *dev : devices) {
        volume::VolumeDevice d;
        d.name = dev->name();
        d.description = dev->description();
        d.portDescription = dev->portDescription();
        d.iconName = dev->iconName();
        d.volume = dev->volume();
        d.muted = dev->mute();
        d.isDefault = (dev == defaultDev);
        out.append(std::move(d));
    }
    return out;
}

} // namespace

VolumeService::VolumeService(QObject *parent)
    : QObject(parent) {
    m_emitTimer.setSingleShot(true);
    m_emitTimer.setInterval(0);
    connect(&m_emitTimer, &QTimer::timeout, this, &VolumeService::stateChanged);
}

void VolumeService::setup() {
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QLatin1String(forestbus::volume.path), this,
                            QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals)) {
        qCritical() << "Failed to register" << forestbus::volume.path
                    << "on DBus:" << bus.lastError().message();
    }

    m_engine = new PulseAudioEngine(this);
    loadSettings();

    connect(m_engine, &AudioEngine::sinkListChanged, this, [this] {
        attachDevices(m_engine->sinks());
        scheduleStateChanged();
    });
    connect(m_engine, &AudioEngine::sourceListChanged, this, [this] {
        attachDevices(m_engine->sources());
        scheduleStateChanged();
    });
    connect(m_engine, &AudioEngine::defaultSinkChanged, this, [this] { scheduleStateChanged(); });
    connect(m_engine, &AudioEngine::defaultSourceChanged, this, [this] { scheduleStateChanged(); });
    connect(m_engine, &AudioEngine::readyChanged, this, [this] { scheduleStateChanged(); });
    attachDevices(m_engine->sinks());
    attachDevices(m_engine->sources());
}

void VolumeService::loadSettings() {
    QSettings settings(QStringLiteral("Forest"), QLatin1String(volumeconfig::settings_app));
    settings.sync();
    m_step = qBound(volumeconfig::step_min,
                    settings.value(QLatin1String(volumeconfig::step), volumeconfig::step_default).toInt(),
                    volumeconfig::step_max);
    const bool overdrive = settings.value(QLatin1String(volumeconfig::allow_overdrive),
                                          volumeconfig::allow_overdrive_default).toBool();
    m_maxVolume = overdrive ? volumeconfig::overdrive_max_volume : volumeconfig::normal_max_volume;
    if (m_engine)
        m_engine->setMaxVolumePercent(m_maxVolume);
}

void VolumeService::attachDevices(const QList<AudioDevice *> &devices) {
    for (AudioDevice *dev : devices) {
        connect(dev, &AudioDevice::volumeChanged, this, &VolumeService::scheduleStateChanged, Qt::UniqueConnection);
        connect(dev, &AudioDevice::muteChanged, this, &VolumeService::scheduleStateChanged, Qt::UniqueConnection);
        connect(dev, &AudioDevice::descriptionChanged, this, &VolumeService::scheduleStateChanged, Qt::UniqueConnection);
        connect(dev, &AudioDevice::portDescriptionChanged, this, &VolumeService::scheduleStateChanged, Qt::UniqueConnection);
        connect(dev, &AudioDevice::iconNameChanged, this, &VolumeService::scheduleStateChanged, Qt::UniqueConnection);
    }
}

void VolumeService::scheduleStateChanged() {
    if (!m_emitTimer.isActive())
        m_emitTimer.start();
}

AudioDevice *VolumeService::resolveSink(const QString &sinkName) const {
    if (!m_engine)
        return nullptr;
    if (sinkName.isEmpty())
        return m_engine->defaultSink();
    for (AudioDevice *dev : m_engine->sinks())
        if (dev->name() == sinkName)
            return dev;
    return nullptr;
}

AudioDevice *VolumeService::resolveSource(const QString &sourceName) const {
    if (!m_engine)
        return nullptr;
    if (sourceName.isEmpty())
        return m_engine->defaultSource();
    for (AudioDevice *dev : m_engine->sources())
        if (dev->name() == sourceName)
            return dev;
    return nullptr;
}

void VolumeService::volumeUp() {
    stepVolume(m_step);
}

void VolumeService::volumeDown() {
    stepVolume(-m_step);
}

void VolumeService::stepVolume(int deltaPercent) {
    if (AudioDevice *sink = resolveSink(QString()))
        sink->setVolume(qBound(0, sink->volume() + deltaPercent, m_maxVolume));
}

void VolumeService::toggleMute() {
    if (AudioDevice *sink = resolveSink(QString()))
        sink->toggleMute();
}

void VolumeService::toggleMicMute() {
    if (AudioDevice *source = resolveSource(QString()))
        source->toggleMute();
}

QString VolumeService::getState() const {
    volume::VolumeState state;
    state.connected = m_engine && m_engine->isReady();
    state.defaultSink = m_engine ? m_engine->defaultSinkName() : QString();
    state.defaultSource = m_engine ? m_engine->defaultSourceName() : QString();
    state.maxVolume = m_maxVolume;
    state.step = m_step;

    if (m_engine) {
        state.sinks = snapshotDevices(m_engine->sinks(), m_engine->defaultSink());
        state.sources = snapshotDevices(m_engine->sources(), m_engine->defaultSource());
    }
    return volume::toJson(state);
}

void VolumeService::setVolume(const QString &sinkName, int percent) {
    if (AudioDevice *sink = resolveSink(sinkName))
        sink->setVolume(qBound(0, percent, m_maxVolume));
}

void VolumeService::setMute(const QString &sinkName, bool muted) {
    if (AudioDevice *sink = resolveSink(sinkName))
        sink->setMute(muted);
}

void VolumeService::setDefaultSink(const QString &sinkName) {
    if (!m_engine || sinkName.isEmpty())
        return;
    if (AudioDevice *sink = resolveSink(sinkName))
        m_engine->setDefaultSink(sink);
}

void VolumeService::setSourceVolume(const QString &sourceName, int percent) {
    if (AudioDevice *source = resolveSource(sourceName))
        source->setVolume(qBound(0, percent, m_maxVolume));
}

void VolumeService::setSourceMute(const QString &sourceName, bool muted) {
    if (AudioDevice *source = resolveSource(sourceName))
        source->setMute(muted);
}

void VolumeService::setDefaultSource(const QString &sourceName) {
    if (!m_engine || sourceName.isEmpty())
        return;
    if (AudioDevice *source = resolveSource(sourceName))
        m_engine->setDefaultSource(source);
}

void VolumeService::reloadSettings() {
    loadSettings();
    scheduleStateChanged();
}
