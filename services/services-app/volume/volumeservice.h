// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef VOLUMESERVICE_H
#define VOLUMESERVICE_H

#include "volumestate.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

class AudioDevice;
class AudioEngine;

class VolumeService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.volume")

public:
    explicit VolumeService(QObject *parent = nullptr);
    ~VolumeService() override = default;

    void setup();

public slots:
    Q_SCRIPTABLE void volumeUp();
    Q_SCRIPTABLE void volumeDown();
    Q_SCRIPTABLE void stepVolume(int deltaPercent);
    Q_SCRIPTABLE void toggleMute();
    Q_SCRIPTABLE void toggleMicMute();

    Q_SCRIPTABLE QString getState() const;
    Q_SCRIPTABLE void setVolume(const QString &sinkName, int percent);
    Q_SCRIPTABLE void setMute(const QString &sinkName, bool muted);
    Q_SCRIPTABLE void setDefaultSink(const QString &sinkName);
    Q_SCRIPTABLE void setSourceVolume(const QString &sourceName, int percent);
    Q_SCRIPTABLE void setSourceMute(const QString &sourceName, bool muted);
    Q_SCRIPTABLE void setDefaultSource(const QString &sourceName);
    Q_SCRIPTABLE void reloadSettings();

signals:
    Q_SCRIPTABLE void stateChanged();

private:
    void loadSettings();
    void attachDevices(const QList<AudioDevice *> &devices);
    void scheduleStateChanged();
    AudioDevice *resolveSink(const QString &sinkName) const;
    AudioDevice *resolveSource(const QString &sourceName) const;

    AudioEngine *m_engine = nullptr;
    int m_step = volumeconfig::step_default;
    int m_maxVolume = volumeconfig::normal_max_volume;
    QTimer m_emitTimer;
};

#endif // VOLUMESERVICE_H
