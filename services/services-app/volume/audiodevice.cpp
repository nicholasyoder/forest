// SPDX-License-Identifier: LGPL-3.0-or-later

#include "audiodevice.h"
#include "audioengine.h"

AudioDevice::AudioDevice(AudioDeviceType type, AudioEngine *engine, QObject *parent)
    : QObject(parent), m_engine(engine), m_type(type) {}

void AudioDevice::setName(const QString &name) {
    if (m_name == name)
        return;
    m_name = name;
    emit nameChanged(m_name);
}

void AudioDevice::setDescription(const QString &description) {
    if (m_description == description)
        return;
    m_description = description;
    emit descriptionChanged(m_description);
}

void AudioDevice::setPortDescription(const QString &portDescription) {
    if (m_portDescription == portDescription)
        return;
    m_portDescription = portDescription;
    emit portDescriptionChanged(m_portDescription);
}

void AudioDevice::setIconName(const QString &iconName) {
    if (m_iconName == iconName)
        return;
    m_iconName = iconName;
    emit iconNameChanged(m_iconName);
}

void AudioDevice::setIndex(uint index) {
    if (m_index == index)
        return;
    m_index = index;
    emit indexChanged(m_index);
}

void AudioDevice::setVolumeNoCommit(int volume) {
    volume = qMax(0, volume);
    if (m_volume == volume)
        return;
    m_volume = volume;
    emit volumeChanged(m_volume);
}

void AudioDevice::setVolume(int volume) {
    if (m_engine)
        volume = qBound(0, volume, m_engine->volumeMax(this));
    else
        volume = qMax(0, volume);

    if (m_volume == volume)
        return;

    m_volume = volume;
    emit volumeChanged(m_volume);
    if (m_engine)
        m_engine->commitDeviceVolume(this);
}

void AudioDevice::toggleMute() {
    setMute(!m_mute);
}

void AudioDevice::setMuteNoCommit(bool state) {
    if (m_mute == state)
        return;
    m_mute = state;
    emit muteChanged(m_mute);
}

void AudioDevice::setMute(bool state) {
    if (m_mute == state)
        return;

    m_mute = state;
    emit muteChanged(m_mute);
    if (m_engine)
        m_engine->setMute(this, state);
}
