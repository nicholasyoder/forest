// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef AUDIOENGINE_H
#define AUDIOENGINE_H

#include <QList>
#include <QObject>
#include <QString>

class AudioDevice;

class AudioEngine : public QObject {
    Q_OBJECT

public:
    explicit AudioEngine(QObject *parent = nullptr);
    ~AudioEngine() override;

    const QList<AudioDevice *> &sinks() const { return m_sinks; }
    const QList<AudioDevice *> &sources() const { return m_sources; }
    virtual AudioDevice *defaultSink() const;
    virtual AudioDevice *defaultSource() const;
    virtual QString defaultSinkName() const { return QString(); }
    virtual QString defaultSourceName() const { return QString(); }
    virtual bool isReady() const { return false; }

    virtual int volumeMax(AudioDevice *device) const = 0;
    virtual QString backendName() const = 0;

    virtual bool setDefaultSink(AudioDevice *device);
    virtual bool setDefaultSource(AudioDevice *device);
    virtual void setMaxVolumePercent(int percent);

public slots:
    virtual void commitDeviceVolume(AudioDevice *device) = 0;
    virtual bool setMute(AudioDevice *device, bool state) = 0;

signals:
    void sinkListChanged();
    void sourceListChanged();
    void defaultSinkChanged(AudioDevice *device);
    void defaultSourceChanged(AudioDevice *device);
    void readyChanged(bool ready);

protected:
    QList<AudioDevice *> m_sinks;
    QList<AudioDevice *> m_sources;
};

#endif // AUDIOENGINE_H
