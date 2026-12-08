// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FOREST_SESSIONENV_H
#define FOREST_SESSIONENV_H

#include <QDBusConnection>
#include <QMap>
#include <QProcessEnvironment>
#include <QString>

namespace sessionenv {

struct CursorConfig {
    QString theme;
    int size = 0;
};

// Returns "forest-session-env.<display>", or empty if waylandDisplay is not a safe filename token.
QString markerFilename(const QString &waylandDisplay);

// Per-display activation-environment ownership marker under private $XDG_RUNTIME_DIR.
bool writeActivationEnvMarker(const QString &runtimeDir, const QString &waylandDisplay, qint64 pid);
bool removeActivationEnvMarker(const QString &runtimeDir, const QString &waylandDisplay);
bool hasActiveSessionEnvMarker(const QString &runtimeDir, const QString &waylandDisplay);
bool isCurrentSessionActivationOwner();

QString defaultCursorIndexPath();
CursorConfig readCursorConfig(const QString &indexPath);
bool writeCursorConfig(const QString &indexPath, const QString &theme, int size);

void applyCursorEnvToProcess(const QString &theme, int size);
bool applyCursorEnv(QProcessEnvironment &env, const QString &indexPath = defaultCursorIndexPath());
bool syncProcessCursorEnvFromIndex(const QString &indexPath = defaultCursorIndexPath());

// Pushes env vars to D-Bus UpdateActivationEnvironment and systemd SetEnvironment.
bool pushActivationEnvironment(const QMap<QString, QString> &vars,
                               const QDBusConnection &bus = QDBusConnection::sessionBus(),
                               bool waitForReply = false);

// Pushes XCURSOR_THEME/XCURSOR_SIZE only when the per-display session marker is active.
bool pushCursorActivationEnvironment(const QString &theme, int size,
                                     const QString &runtimeDir = qEnvironmentVariable("XDG_RUNTIME_DIR"),
                                     const QString &waylandDisplay = qEnvironmentVariable("WAYLAND_DISPLAY"),
                                     const QDBusConnection &bus = QDBusConnection::sessionBus(),
                                     bool waitForReply = false);

} // namespace sessionenv

#endif // FOREST_SESSIONENV_H
