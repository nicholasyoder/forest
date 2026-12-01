// SPDX-License-Identifier: LGPL-3.0-or-later

#include "audioengine.h"
#include "audiodevice.h"

namespace {

AudioDevice *findDefault(const QList<AudioDevice *> &devices, const QString &defaultName) {
    if (!defaultName.isEmpty()) {
        for (AudioDevice *dev : devices)
            if (dev->name() == defaultName)
                return dev;
    }
    return devices.isEmpty() ? nullptr : devices.first();
}

} // namespace

AudioEngine::AudioEngine(QObject *parent)
    : QObject(parent) {}

AudioEngine::~AudioEngine() {
    qDeleteAll(m_sinks);
    m_sinks.clear();
    qDeleteAll(m_sources);
    m_sources.clear();
}

AudioDevice *AudioEngine::defaultSink() const {
    return findDefault(m_sinks, defaultSinkName());
}

AudioDevice *AudioEngine::defaultSource() const {
    return findDefault(m_sources, defaultSourceName());
}

bool AudioEngine::setDefaultSink(AudioDevice *) {
    return false;
}

bool AudioEngine::setDefaultSource(AudioDevice *) {
    return false;
}

void AudioEngine::setMaxVolumePercent(int) {}
