// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef AUDIODEVICE_H
#define AUDIODEVICE_H

#include <QObject>
#include <QString>

class AudioEngine;

enum AudioDeviceType {
    Sink = 0,
    Source = 1,
};

class AudioDevice : public QObject {
    Q_OBJECT

public:
    AudioDevice(AudioDeviceType type, AudioEngine *engine, QObject *parent = nullptr);
    ~AudioDevice() override = default;

    int volume() const { return m_volume; }
    bool mute() const { return m_mute; }
    AudioDeviceType type() const { return m_type; }
    const QString &name() const { return m_name; }
    const QString &description() const { return m_description; }
    const QString &portDescription() const { return m_portDescription; }
    const QString &iconName() const { return m_iconName; }
    uint index() const { return m_index; }

    void setName(const QString &name);
    void setDescription(const QString &description);
    void setPortDescription(const QString &portDescription);
    void setIconName(const QString &iconName);
    void setIndex(uint index);

public slots:
    void setVolume(int volume);
    void setVolumeNoCommit(int volume);
    void toggleMute();
    void setMute(bool state);
    void setMuteNoCommit(bool state);

signals:
    void volumeChanged(int volume);
    void muteChanged(bool state);
    void nameChanged(const QString &name);
    void descriptionChanged(const QString &description);
    void portDescriptionChanged(const QString &portDescription);
    void iconNameChanged(const QString &iconName);
    void indexChanged(uint index);

private:
    AudioEngine *m_engine = nullptr;
    int m_volume = 0;
    bool m_mute = false;
    AudioDeviceType m_type = Sink;
    uint m_index = 0;
    QString m_name;
    QString m_description;
    QString m_portDescription;
    QString m_iconName;
};

#endif // AUDIODEVICE_H
