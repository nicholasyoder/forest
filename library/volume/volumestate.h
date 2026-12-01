// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef VOLUMESTATE_H
#define VOLUMESTATE_H

#include "volumeconfig.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace volume {

struct VolumeDevice {
    QString name;
    QString description;
    QString portDescription;
    QString iconName;
    int volume = 0; // percent (0..maxVolume)
    bool muted = false;
    bool isDefault = false;

    QString displayName() const { return description.isEmpty() ? name : description; }
};

struct VolumeState {
    bool connected = false;
    QString defaultSink;
    QString defaultSource;
    int maxVolume = volumeconfig::normal_max_volume;
    int step = volumeconfig::step_default;
    QList<VolumeDevice> sinks;
    QList<VolumeDevice> sources;

    const VolumeDevice *activeSink() const;
    const VolumeDevice *activeSource() const;
};

QString toJson(const VolumeState &state);
VolumeState fromJson(const QString &json);
QString iconForLevel(int volume, bool muted);
QStringList inputIconCandidates(int volume, bool muted);

} // namespace volume

#endif // VOLUMESTATE_H
