// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef CRASHINCIDENT_H
#define CRASHINCIDENT_H

#include <QByteArray>
#include <QByteArrayView>
#include <QString>

namespace crashincident {

inline constexpr char kIncidentFilename[] = "biome-crash-incident";
inline constexpr char kLockerMarkerFilename[] = "forest-locker.locked";

struct CrashIncident {
    QString timestamp;
    qint64 epoch = 0;
    QString display;
    qint64 supervisorPid = 0;
    int signal = 0;
    int exitStatus = -1;
    quint32 count = 0;
};

enum class ClaimResult {
    None,
    IgnoredForeignDisplay,
    Claimed,
    Invalid,
};

bool parseIncident(QByteArrayView data, CrashIncident &out);
bool isLockerMarkerActive(const QString &runtimeDir, const QByteArray &sessionId);

// Atomically claims biome-crash-incident via renameat() + unlinkat() inside a verified
// private runtimeDir. Leaves markers belonging to a different Wayland display untouched.
ClaimResult claimIncident(const QString &runtimeDir, const QString &expectedDisplay, CrashIncident &out);

QString signalName(int sig);
QString formatSummary(const CrashIncident &incident);
QString formatBody(const CrashIncident &incident);

} // namespace crashincident

#endif // CRASHINCIDENT_H
