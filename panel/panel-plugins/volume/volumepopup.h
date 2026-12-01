// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef VOLUMEPOPUP_H
#define VOLUMEPOPUP_H

#include "volumestate.h"

#include <QList>
#include <QSet>
#include <QString>
#include <QWidget>

class DeviceRow;
class QLabel;
class QScrollArea;
class QVBoxLayout;

class VolumePopup : public QWidget {
    Q_OBJECT

public:
    explicit VolumePopup(QWidget *parent = nullptr);

    void setState(const volume::VolumeState &state,
                  const QSet<QString> &hiddenSinks,
                  const QSet<QString> &hiddenSources,
                  bool showInputs);

signals:
    void volumeRequested(const QString &sinkName, int percent);
    void muteRequested(const QString &sinkName, bool muted);
    void defaultSinkRequested(const QString &sinkName);
    void sourceVolumeRequested(const QString &sourceName, int percent);
    void sourceMuteRequested(const QString &sourceName, bool muted);
    void defaultSourceRequested(const QString &sourceName);

private:
    void rebuild(const QList<volume::VolumeDevice> &visibleSinks,
                 const QList<volume::VolumeDevice> &visibleSources,
                 const volume::VolumeState &state,
                 bool showSinkSelector,
                 bool showSourceSelector);
    void updateScrollHeight();

    QScrollArea *m_scroll = nullptr;
    QWidget *m_container = nullptr;
    QVBoxLayout *m_listLayout = nullptr;
    QLabel *m_emptyLabel = nullptr;

    QList<DeviceRow *> m_sinkRows;
    QList<DeviceRow *> m_sourceRows;
    bool m_showingSinkSelector = false;
    bool m_showingSourceSelector = false;
    bool m_showingHeaders = false;
    bool m_wasConnected = false;
};

#endif // VOLUMEPOPUP_H
