// SPDX-License-Identifier: LGPL-3.0-or-later

#include "volumestate.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace volume {

namespace {

const VolumeDevice *findActive(const QList<VolumeDevice> &devices, const QString &defaultName) {
    for (const VolumeDevice &d : devices)
        if (d.isDefault)
            return &d;
    if (!defaultName.isEmpty()) {
        for (const VolumeDevice &d : devices)
            if (d.name == defaultName)
                return &d;
    }
    return devices.isEmpty() ? nullptr : &devices.first();
}

QJsonArray encodeDevices(const QList<VolumeDevice> &devices) {
    QJsonArray arr;
    for (const VolumeDevice &d : devices) {
        QJsonObject o;
        o[QStringLiteral("name")] = d.name;
        o[QStringLiteral("description")] = d.description;
        if (!d.portDescription.isEmpty())
            o[QStringLiteral("portDescription")] = d.portDescription;
        if (!d.iconName.isEmpty())
            o[QStringLiteral("iconName")] = d.iconName;
        o[QStringLiteral("volume")] = d.volume;
        o[QStringLiteral("muted")] = d.muted;
        o[QStringLiteral("isDefault")] = d.isDefault;
        arr.append(o);
    }
    return arr;
}

QList<VolumeDevice> decodeDevices(const QJsonArray &arr) {
    QList<VolumeDevice> out;
    out.reserve(arr.size());
    for (const QJsonValue &v : arr) {
        if (!v.isObject())
            continue;
        const QJsonObject o = v.toObject();
        VolumeDevice d;
        d.name = o.value(QStringLiteral("name")).toString();
        d.description = o.value(QStringLiteral("description")).toString();
        d.portDescription = o.value(QStringLiteral("portDescription")).toString();
        d.iconName = o.value(QStringLiteral("iconName")).toString();
        d.volume = o.value(QStringLiteral("volume")).toInt();
        d.muted = o.value(QStringLiteral("muted")).toBool();
        d.isDefault = o.value(QStringLiteral("isDefault")).toBool();
        out.append(std::move(d));
    }
    return out;
}

} // namespace

const VolumeDevice *VolumeState::activeSink() const {
    return findActive(sinks, defaultSink);
}

const VolumeDevice *VolumeState::activeSource() const {
    return findActive(sources, defaultSource);
}

QString toJson(const VolumeState &state) {
    QJsonObject root;
    root[QStringLiteral("connected")] = state.connected;
    root[QStringLiteral("defaultSink")] = state.defaultSink;
    root[QStringLiteral("defaultSource")] = state.defaultSource;
    root[QStringLiteral("maxVolume")] = state.maxVolume;
    root[QStringLiteral("step")] = state.step;
    root[QStringLiteral("sinks")] = encodeDevices(state.sinks);
    root[QStringLiteral("sources")] = encodeDevices(state.sources);
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

VolumeState fromJson(const QString &json) {
    VolumeState state;
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    if (!doc.isObject())
        return state;

    const QJsonObject root = doc.object();
    state.connected = root.value(QStringLiteral("connected")).toBool();
    state.defaultSink = root.value(QStringLiteral("defaultSink")).toString();
    state.defaultSource = root.value(QStringLiteral("defaultSource")).toString();
    state.maxVolume = qMax(1, root.value(QStringLiteral("maxVolume")).toInt(volumeconfig::normal_max_volume));
    state.step = qBound(volumeconfig::step_min,
                        root.value(QStringLiteral("step")).toInt(volumeconfig::step_default),
                        volumeconfig::step_max);
    state.sinks = decodeDevices(root.value(QStringLiteral("sinks")).toArray());
    state.sources = decodeDevices(root.value(QStringLiteral("sources")).toArray());
    return state;
}

QString iconForLevel(int volume, bool muted) {
    if (muted || volume <= 0)
        return QStringLiteral("audio-volume-muted");
    if (volume < 34)
        return QStringLiteral("audio-volume-low");
    if (volume < 67)
        return QStringLiteral("audio-volume-medium");
    return QStringLiteral("audio-volume-high");
}

QStringList inputIconCandidates(int volume, bool muted) {
    if (muted || volume <= 0) {
        return {
            QStringLiteral("microphone-sensitivity-muted"),
            QStringLiteral("audio-input-microphone-muted"),
            QStringLiteral("audio-input-microphone")
        };
    }
    if (volume < 34) {
        return {
            QStringLiteral("microphone-sensitivity-low"),
            QStringLiteral("audio-input-microphone-low"),
            QStringLiteral("audio-input-microphone")
        };
    }
    if (volume < 67) {
        return {
            QStringLiteral("microphone-sensitivity-medium"),
            QStringLiteral("audio-input-microphone-medium"),
            QStringLiteral("audio-input-microphone")
        };
    }
    return {
        QStringLiteral("microphone-sensitivity-high"),
        QStringLiteral("audio-input-microphone-high"),
        QStringLiteral("audio-input-microphone")
    };
}

} // namespace volume
