// SPDX-License-Identifier: LGPL-3.0-or-later

#include "pulseaudioengine.h"

#include <QDebug>
#include <QMetaObject>
#include <QtMath>

#include <algorithm>

namespace {

constexpr int kInitialReconnectMs = 500;
constexpr int kMaxReconnectMs = 5000;

int rawToPercent(pa_volume_t v) {
    return qRound(static_cast<double>(v) * 100.0 / static_cast<double>(PA_VOLUME_NORM));
}

pa_volume_t percentToRaw(int percent) {
    const double scaled = static_cast<double>(qMax(0, percent)) * static_cast<double>(PA_VOLUME_NORM) / 100.0;
    return static_cast<pa_volume_t>(qRound(scaled));
}

QString iconFromProplist(const pa_proplist *props, AudioDeviceType type) {
    if (props) {
        if (const char *icon = pa_proplist_gets(props, PA_PROP_DEVICE_ICON_NAME); icon && *icon)
            return QString::fromUtf8(icon);
        if (const char *ff = pa_proplist_gets(props, PA_PROP_DEVICE_FORM_FACTOR); ff && *ff) {
            const QString form = QString::fromUtf8(ff).toLower();
            if (form == QLatin1String("headset"))
                return QStringLiteral("audio-headset");
            if (form == QLatin1String("headphone"))
                return QStringLiteral("audio-headphones");
            if (form == QLatin1String("hdmi") || form == QLatin1String("tv"))
                return QStringLiteral("video-display");
            if (form == QLatin1String("microphone") || form == QLatin1String("webcam"))
                return QStringLiteral("audio-input-microphone");
            if (form == QLatin1String("speaker") || form == QLatin1String("hifi") || form == QLatin1String("internal"))
                return type == Source ? QStringLiteral("audio-input-microphone") : QStringLiteral("audio-speakers");
        }
    }
    return type == Source ? QStringLiteral("audio-input-microphone") : QStringLiteral("audio-card");
}

bool deviceLess(const AudioDevice *a, const AudioDevice *b) {
    const int cmp = QString::compare(a->description(), b->description(), Qt::CaseInsensitive);
    return cmp != 0 ? cmp < 0 : a->name() < b->name();
}

} // namespace

PulseAudioEngine::PulseAudioEngine(QObject *parent)
    : AudioEngine(parent) {
    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &PulseAudioEngine::connectContext);

    m_mainLoop = pa_threaded_mainloop_new();
    if (!m_mainLoop) {
        qWarning() << "PulseAudioEngine: failed to create mainloop";
        return;
    }

    if (pa_threaded_mainloop_start(m_mainLoop) != 0) {
        qWarning() << "PulseAudioEngine: failed to start mainloop";
        pa_threaded_mainloop_free(m_mainLoop);
        m_mainLoop = nullptr;
        return;
    }

    m_mainLoopApi = pa_threaded_mainloop_get_api(m_mainLoop);
    connectContext();
}

PulseAudioEngine::~PulseAudioEngine() {
    m_reconnectTimer.stop();
    if (m_mainLoop) {
        teardownContext();
        pa_threaded_mainloop_stop(m_mainLoop);
        pa_threaded_mainloop_free(m_mainLoop);
        m_mainLoop = nullptr;
    }
}

void PulseAudioEngine::teardownContext() {
    if (!m_mainLoop || !m_context)
        return;

    pa_threaded_mainloop_lock(m_mainLoop);
    pa_context_set_state_callback(m_context, nullptr, nullptr);
    pa_context_set_subscribe_callback(m_context, nullptr, nullptr);
    pa_context_disconnect(m_context);
    pa_context_unref(m_context);
    m_context = nullptr;
    pa_threaded_mainloop_unlock(m_mainLoop);
}

void PulseAudioEngine::scheduleReconnect() {
    if (!m_mainLoop || m_reconnectTimer.isActive())
        return;
    m_reconnectTimer.start(m_reconnectDelayMs);
    m_reconnectDelayMs = qMin(m_reconnectDelayMs * 2, kMaxReconnectMs);
}

void PulseAudioEngine::clearDevices() {
    const bool hadSinks = !m_sinks.isEmpty();
    const bool hadSources = !m_sources.isEmpty();
    const bool hadDefaultSink = !m_defaultSinkName.isEmpty();
    const bool hadDefaultSource = !m_defaultSourceName.isEmpty();

    m_cVolumeMap.clear();
    qDeleteAll(m_sinks);
    m_sinks.clear();
    qDeleteAll(m_sources);
    m_sources.clear();
    m_defaultSinkName.clear();
    m_defaultSourceName.clear();

    if (hadSinks)
        emit sinkListChanged();
    if (hadSinks || hadDefaultSink)
        emit defaultSinkChanged(nullptr);
    if (hadSources)
        emit sourceListChanged();
    if (hadSources || hadDefaultSource)
        emit defaultSourceChanged(nullptr);
}

void PulseAudioEngine::connectContext() {
    m_reconnectTimer.stop();
    if (!m_mainLoop)
        return;

    teardownContext();

    pa_threaded_mainloop_lock(m_mainLoop);
    m_context = pa_context_new(m_mainLoopApi, "forest-volume");
    if (!m_context) {
        pa_threaded_mainloop_unlock(m_mainLoop);
        qWarning() << "PulseAudioEngine: pa_context_new failed";
        scheduleReconnect();
        return;
    }

    pa_context_set_state_callback(m_context, contextStateCallback, this);
    pa_context_set_subscribe_callback(m_context, contextSubscriptionCallback, this);

    if (pa_context_connect(m_context, nullptr, PA_CONTEXT_NOFLAGS, nullptr) < 0) {
        const QString err = QString::fromUtf8(pa_strerror(pa_context_errno(m_context)));
        pa_context_set_state_callback(m_context, nullptr, nullptr);
        pa_context_set_subscribe_callback(m_context, nullptr, nullptr);
        pa_context_unref(m_context);
        m_context = nullptr;
        pa_threaded_mainloop_unlock(m_mainLoop);
        qWarning() << "PulseAudioEngine: connect failed:" << err;
        scheduleReconnect();
        return;
    }

    pa_threaded_mainloop_unlock(m_mainLoop);
}

void PulseAudioEngine::contextStateCallback(pa_context *ctx, void *userdata) {
    auto *self = static_cast<PulseAudioEngine *>(userdata);
    const pa_context_state_t state = pa_context_get_state(ctx);
    QString err;
    if (state == PA_CONTEXT_FAILED)
        err = QString::fromUtf8(pa_strerror(pa_context_errno(ctx)));

    QMetaObject::invokeMethod(self, [self, ctx, state, err] {
        self->onContextStateChanged(ctx, state, err);
    }, Qt::QueuedConnection);
}

void PulseAudioEngine::contextSubscriptionCallback(pa_context *ctx, pa_subscription_event_type_t type,
                                                   uint32_t idx, void *userdata) {
    auto *self = static_cast<PulseAudioEngine *>(userdata);
    const auto facility = static_cast<pa_subscription_event_type_t>(type & PA_SUBSCRIPTION_EVENT_FACILITY_MASK);
    const auto opType = static_cast<pa_subscription_event_type_t>(type & PA_SUBSCRIPTION_EVENT_TYPE_MASK);

    if (facility == PA_SUBSCRIPTION_EVENT_SINK) {
        if (opType == PA_SUBSCRIPTION_EVENT_REMOVE) {
            QMetaObject::invokeMethod(self, [self, ctx, idx] {
                self->onDeviceRemoved(ctx, Sink, idx);
            }, Qt::QueuedConnection);
        } else if (opType == PA_SUBSCRIPTION_EVENT_NEW || opType == PA_SUBSCRIPTION_EVENT_CHANGE) {
            if (pa_operation *op = pa_context_get_sink_info_by_index(ctx, idx, sinkInfoCallback, userdata))
                pa_operation_unref(op);
        }
    } else if (facility == PA_SUBSCRIPTION_EVENT_SOURCE) {
        if (opType == PA_SUBSCRIPTION_EVENT_REMOVE) {
            QMetaObject::invokeMethod(self, [self, ctx, idx] {
                self->onDeviceRemoved(ctx, Source, idx);
            }, Qt::QueuedConnection);
        } else if (opType == PA_SUBSCRIPTION_EVENT_NEW || opType == PA_SUBSCRIPTION_EVENT_CHANGE) {
            if (pa_operation *op = pa_context_get_source_info_by_index(ctx, idx, sourceInfoCallback, userdata))
                pa_operation_unref(op);
        }
    } else if (facility == PA_SUBSCRIPTION_EVENT_SERVER && opType == PA_SUBSCRIPTION_EVENT_CHANGE) {
        if (pa_operation *op = pa_context_get_server_info(ctx, serverInfoCallback, userdata))
            pa_operation_unref(op);
    }
}

void PulseAudioEngine::serverInfoCallback(pa_context *ctx, const pa_server_info *info, void *userdata) {
    if (!info)
        return;
    auto *self = static_cast<PulseAudioEngine *>(userdata);
    const QString defSink = info->default_sink_name ? QString::fromUtf8(info->default_sink_name) : QString();
    const QString defSource = info->default_source_name ? QString::fromUtf8(info->default_source_name) : QString();
    QMetaObject::invokeMethod(self, [self, ctx, defSink, defSource] {
        self->onServerInfoReceived(ctx, defSink, defSource);
    }, Qt::QueuedConnection);
}

void PulseAudioEngine::sinkInfoCallback(pa_context *ctx, const pa_sink_info *info, int eol, void *userdata) {
    if (eol != 0 || !info)
        return;
    auto *self = static_cast<PulseAudioEngine *>(userdata);

    DeviceSnapshot snap;
    snap.type = Sink;
    snap.name = QString::fromUtf8(info->name ? info->name : "");
    snap.description = QString::fromUtf8(info->description ? info->description : "");
    if (info->active_port && info->active_port->description)
        snap.portDescription = QString::fromUtf8(info->active_port->description);
    snap.iconName = iconFromProplist(info->proplist, Sink);
    snap.index = info->index;
    snap.mute = info->mute != 0;
    snap.volume = info->volume;

    QMetaObject::invokeMethod(self, [self, ctx, snap = std::move(snap)] {
        self->onDeviceInfoReceived(ctx, snap);
    }, Qt::QueuedConnection);
}

void PulseAudioEngine::sourceInfoCallback(pa_context *ctx, const pa_source_info *info, int eol, void *userdata) {
    if (eol != 0 || !info)
        return;
    // Skip virtual monitor sources of output sinks; expose only real input devices.
    if (info->monitor_of_sink != PA_INVALID_INDEX)
        return;
    auto *self = static_cast<PulseAudioEngine *>(userdata);

    DeviceSnapshot snap;
    snap.type = Source;
    snap.name = QString::fromUtf8(info->name ? info->name : "");
    snap.description = QString::fromUtf8(info->description ? info->description : "");
    if (info->active_port && info->active_port->description)
        snap.portDescription = QString::fromUtf8(info->active_port->description);
    snap.iconName = iconFromProplist(info->proplist, Source);
    snap.index = info->index;
    snap.mute = info->mute != 0;
    snap.volume = info->volume;

    QMetaObject::invokeMethod(self, [self, ctx, snap = std::move(snap)] {
        self->onDeviceInfoReceived(ctx, snap);
    }, Qt::QueuedConnection);
}

void PulseAudioEngine::onContextStateChanged(pa_context *ctx, pa_context_state_t state, const QString &error) {
    if (ctx != m_context)
        return;

    if (state == PA_CONTEXT_READY) {
        m_reconnectDelayMs = kInitialReconnectMs;
        if (!m_ready) {
            m_ready = true;
            emit readyChanged(true);
        }

        pa_threaded_mainloop_lock(m_mainLoop);
        if (m_context) {
            const auto mask = static_cast<pa_subscription_mask_t>(
                PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SOURCE | PA_SUBSCRIPTION_MASK_SERVER);
            if (pa_operation *op = pa_context_subscribe(m_context, mask, nullptr, nullptr))
                pa_operation_unref(op);
            if (pa_operation *op = pa_context_get_server_info(m_context, serverInfoCallback, this))
                pa_operation_unref(op);
            if (pa_operation *op = pa_context_get_sink_info_list(m_context, sinkInfoCallback, this))
                pa_operation_unref(op);
            if (pa_operation *op = pa_context_get_source_info_list(m_context, sourceInfoCallback, this))
                pa_operation_unref(op);
        }
        pa_threaded_mainloop_unlock(m_mainLoop);
    } else if (state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED) {
        if (state == PA_CONTEXT_FAILED)
            qWarning() << "PulseAudioEngine: connection lost:" << error;
        teardownContext();
        clearDevices();
        if (m_ready) {
            m_ready = false;
            emit readyChanged(false);
        }
        scheduleReconnect();
    }
}

void PulseAudioEngine::onServerInfoReceived(pa_context *ctx, const QString &defaultSinkName,
                                            const QString &defaultSourceName) {
    if (ctx != m_context)
        return;

    if (m_defaultSinkName != defaultSinkName) {
        m_defaultSinkName = defaultSinkName;
        emit defaultSinkChanged(defaultSink());
    }
    if (m_defaultSourceName != defaultSourceName) {
        m_defaultSourceName = defaultSourceName;
        emit defaultSourceChanged(defaultSource());
    }
}

void PulseAudioEngine::onDeviceInfoReceived(pa_context *ctx, const DeviceSnapshot &snap) {
    if (ctx != m_context || snap.name.isEmpty())
        return;

    const bool isSource = (snap.type == Source);
    QList<AudioDevice *> &list = isSource ? m_sources : m_sinks;
    AudioDevice *prevDefault = isSource ? defaultSource() : defaultSink();

    AudioDevice *dev = nullptr;
    for (AudioDevice *existing : list) {
        if (existing->name() == snap.name) {
            dev = existing;
            break;
        }
    }

    const bool isNew = (dev == nullptr);
    if (isNew)
        dev = new AudioDevice(snap.type, this, this);

    dev->setName(snap.name);
    dev->setIndex(snap.index);
    dev->setDescription(snap.description);
    dev->setPortDescription(snap.portDescription);
    dev->setIconName(snap.iconName);
    m_cVolumeMap.insert(dev, snap.volume);

    const pa_volume_t maxChan = pa_cvolume_max(&snap.volume);
    dev->setMuteNoCommit(snap.mute);
    dev->setVolumeNoCommit(rawToPercent(maxChan));

    if (isNew) {
        list.insert(std::lower_bound(list.begin(), list.end(), dev, deviceLess), dev);
        if (isSource) {
            emit sourceListChanged();
            if (defaultSource() != prevDefault)
                emit defaultSourceChanged(defaultSource());
        } else {
            emit sinkListChanged();
            if (defaultSink() != prevDefault)
                emit defaultSinkChanged(defaultSink());
        }
    }
}

void PulseAudioEngine::onDeviceRemoved(pa_context *ctx, AudioDeviceType type, uint32_t idx) {
    if (ctx != m_context)
        return;

    const bool isSource = (type == Source);
    QList<AudioDevice *> &list = isSource ? m_sources : m_sinks;

    auto it = std::find_if(list.begin(), list.end(), [idx](AudioDevice *dev) {
        return dev->index() == idx;
    });
    if (it == list.end())
        return;

    AudioDevice *removed = *it;
    const bool wasDefault = (removed == (isSource ? defaultSource() : defaultSink()));
    m_cVolumeMap.remove(removed);
    list.erase(it);
    delete removed;

    if (isSource) {
        emit sourceListChanged();
        if (wasDefault)
            emit defaultSourceChanged(defaultSource());
    } else {
        emit sinkListChanged();
        if (wasDefault)
            emit defaultSinkChanged(defaultSink());
    }
}

void PulseAudioEngine::commitDeviceVolume(AudioDevice *device) {
    if (!device || !m_ready || !m_mainLoop || !m_context)
        return;

    const pa_volume_t target = percentToRaw(qBound(0, device->volume(), m_maxVolumePercent));
    pa_cvolume cv = m_cVolumeMap.value(device);
    if (cv.channels == 0 || cv.channels > PA_CHANNELS_MAX)
        pa_cvolume_set(&cv, 2, target);
    else if (pa_cvolume_max(&cv) > 0)
        pa_cvolume_scale(&cv, target);
    else
        pa_cvolume_set(&cv, cv.channels, target);

    m_cVolumeMap.insert(device, cv);

    pa_threaded_mainloop_lock(m_mainLoop);
    if (m_context) {
        pa_operation *op = (device->type() == Source)
            ? pa_context_set_source_volume_by_index(m_context, device->index(), &cv, nullptr, nullptr)
            : pa_context_set_sink_volume_by_index(m_context, device->index(), &cv, nullptr, nullptr);
        if (op)
            pa_operation_unref(op);
    }
    pa_threaded_mainloop_unlock(m_mainLoop);
}

bool PulseAudioEngine::setMute(AudioDevice *device, bool state) {
    if (!device || !m_ready || !m_mainLoop || !m_context)
        return false;

    pa_threaded_mainloop_lock(m_mainLoop);
    if (m_context) {
        pa_operation *op = (device->type() == Source)
            ? pa_context_set_source_mute_by_index(m_context, device->index(), state ? 1 : 0, nullptr, nullptr)
            : pa_context_set_sink_mute_by_index(m_context, device->index(), state ? 1 : 0, nullptr, nullptr);
        if (op)
            pa_operation_unref(op);
    }
    pa_threaded_mainloop_unlock(m_mainLoop);
    return true;
}

bool PulseAudioEngine::setDefaultSink(AudioDevice *device) {
    if (!device || !m_ready || !m_mainLoop || !m_context)
        return false;

    const QByteArray name = device->name().toUtf8();
    if (name.isEmpty())
        return false;

    pa_threaded_mainloop_lock(m_mainLoop);
    bool ok = false;
    if (m_context) {
        if (pa_operation *op = pa_context_set_default_sink(m_context, name.constData(), nullptr, nullptr)) {
            pa_operation_unref(op);
            ok = true;
        }
    }
    pa_threaded_mainloop_unlock(m_mainLoop);
    return ok;
}

bool PulseAudioEngine::setDefaultSource(AudioDevice *device) {
    if (!device || !m_ready || !m_mainLoop || !m_context)
        return false;

    const QByteArray name = device->name().toUtf8();
    if (name.isEmpty())
        return false;

    pa_threaded_mainloop_lock(m_mainLoop);
    bool ok = false;
    if (m_context) {
        if (pa_operation *op = pa_context_set_default_source(m_context, name.constData(), nullptr, nullptr)) {
            pa_operation_unref(op);
            ok = true;
        }
    }
    pa_threaded_mainloop_unlock(m_mainLoop);
    return ok;
}

void PulseAudioEngine::setMaxVolumePercent(int percent) {
    m_maxVolumePercent = qMax(volumeconfig::normal_max_volume, percent);
}
