// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PULSEAUDIOENGINE_H
#define PULSEAUDIOENGINE_H

#include "audiodevice.h"
#include "audioengine.h"
#include "volumeconfig.h"

#include <QHash>
#include <QString>
#include <QTimer>

#include <pulse/pulseaudio.h>

class PulseAudioEngine : public AudioEngine {
    Q_OBJECT

public:
    explicit PulseAudioEngine(QObject *parent = nullptr);
    ~PulseAudioEngine() override;

    QString backendName() const override { return QStringLiteral("PulseAudio"); }
    QString defaultSinkName() const override { return m_defaultSinkName; }
    QString defaultSourceName() const override { return m_defaultSourceName; }
    bool isReady() const override { return m_ready; }
    int volumeMax(AudioDevice *) const override { return m_maxVolumePercent; }

    bool setDefaultSink(AudioDevice *device) override;
    bool setDefaultSource(AudioDevice *device) override;
    void setMaxVolumePercent(int percent) override;

public slots:
    void commitDeviceVolume(AudioDevice *device) override;
    bool setMute(AudioDevice *device, bool state) override;

private:
    struct DeviceSnapshot {
        AudioDeviceType type = Sink;
        QString name;
        QString description;
        QString portDescription;
        QString iconName;
        uint32_t index = PA_INVALID_INDEX;
        bool mute = false;
        pa_cvolume volume{};
    };

    static void contextStateCallback(pa_context *ctx, void *userdata);
    static void contextSubscriptionCallback(pa_context *ctx, pa_subscription_event_type_t type,
                                            uint32_t idx, void *userdata);
    static void serverInfoCallback(pa_context *ctx, const pa_server_info *info, void *userdata);
    static void sinkInfoCallback(pa_context *ctx, const pa_sink_info *info, int eol, void *userdata);
    static void sourceInfoCallback(pa_context *ctx, const pa_source_info *info, int eol, void *userdata);

    void connectContext();
    void teardownContext();
    void scheduleReconnect();
    void clearDevices();

    void onContextStateChanged(pa_context *ctx, pa_context_state_t state, const QString &error);
    void onServerInfoReceived(pa_context *ctx, const QString &defaultSinkName, const QString &defaultSourceName);
    void onDeviceInfoReceived(pa_context *ctx, const DeviceSnapshot &snap);
    void onDeviceRemoved(pa_context *ctx, AudioDeviceType type, uint32_t idx);

    pa_threaded_mainloop *m_mainLoop = nullptr;
    pa_mainloop_api *m_mainLoopApi = nullptr;
    pa_context *m_context = nullptr;

    bool m_ready = false;
    int m_maxVolumePercent = volumeconfig::normal_max_volume;
    QString m_defaultSinkName;
    QString m_defaultSourceName;
    QHash<AudioDevice *, pa_cvolume> m_cVolumeMap;

    QTimer m_reconnectTimer;
    int m_reconnectDelayMs = 500;
};

#endif // PULSEAUDIOENGINE_H
