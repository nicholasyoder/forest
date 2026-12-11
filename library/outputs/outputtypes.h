// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef OUTPUTTYPES_H
#define OUTPUTTYPES_H

#include <QHash>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>

struct OutputModeInfo {
    QSize size;
    int refresh = 0; // mHz, 0 = unknown
    bool preferred = false;
};

// One head as of the last manager `done`.
struct OutputHeadInfo {
    QString name; // connector, e.g. "DP-1"
    QString description;
    QString make;
    QString model;
    QString serial;
    QList<OutputModeInfo> modes;
    int currentMode = -1; // index into modes, -1 when disabled
    bool enabled = false;
    QPoint pos;
    int transform = 0; // wl_output_transform
    double scale = 1.0;
    bool adaptiveSync = false;

    const OutputModeInfo *current() const { return currentMode >= 0 ? &modes[currentMode] : nullptr; }
};

struct OutputState {
    QList<OutputHeadInfo> heads;
    bool adaptiveSyncSupported = false; // manager bound at v4+
};

// Desired settings for one output: an apply request, or one output of a profile.
struct OutputConfig {
    QString connector;
    QString key; // identity key, see identityKeys()
    bool enabled = true;
    QSize size;
    int refresh = 0;
    double scale = 1.0;
    QPoint pos;
    int transform = 0;
    bool adaptiveSync = false;
    // False omits the protocol setter so the compositor keeps its remembered value.
    bool setPosition = true;
    bool setScale = true;
    bool setTransform = true;
    bool setAdaptiveSync = true;
};

using OutputLayout = QList<OutputConfig>;

namespace outputs {

// The layout's entry for `connector`, or nullptr.
const OutputConfig *find(const OutputLayout &layout, const QString &connector);
OutputConfig *find(OutputLayout &layout, const QString &connector);
bool isEnabled(const OutputLayout &layout, const QString &connector);

// Short label for a head: its model, else its make.
QString headLabel(const OutputHeadInfo &head);

// "3840x2160@60000" (refresh in mHz).
QString modeToString(QSize size, int refresh);
bool modeFromString(const QString &str, QSize *size, int *refresh);

// wlr-randr names: normal, 90, 180, 270, flipped, flipped-90, ...
QString transformToString(int transform);
int transformFromString(const QString &str);

// Connector -> identity key: make|model|serial when the serial is non-empty and
// unique among the heads, else the connector name.
QHash<QString, QString> identityKeys(const OutputState &state);

// Live layout of every head, including disabled ones.
OutputLayout currentLayout(const OutputState &state);

// True when applying `layout` wouldn't change anything.
bool layoutMatchesState(const OutputLayout &layout, const OutputState &state);

// Logical size, truncated exactly like the compositor (wl_fixed scale, float division).
QSize effectiveSize(const OutputConfig &config);
QRect layoutRect(const OutputConfig &config);

// The enabled outputs form one group, sharing edges or overlapping. Corner-only
// contact doesn't count (Biome rejects such layouts).
bool isConnected(const OutputLayout &layout);
// Shifts the layout so the enabled outputs' top-left is (0,0).
OutputLayout normalized(OutputLayout layout);
// Connector of the top-left enabled output, or empty.
QString topLeft(const OutputLayout &layout);

// Changes that can leave a screen dark: enabled, mode, scale or transform.
bool needsConfirm(const OutputLayout &before, const OutputLayout &after);

// Forest.conf's display/primary_screen: the connector chosen as primary, or empty.
QString savedPrimary();
// Writes it and syncs before other processes hear about it; false if unchanged or `name` is empty.
bool savePrimary(const QString &name);
// Index of the screen named `saved`, else of the top-left one (-1 when empty).
int pickPrimary(const QString &saved, const QStringList &names, const QList<QPoint> &positions);

// D-Bus payload: {"outputs":[…],"primary":"DP-1"}. Identity keys aren't included.
QString layoutToJson(const OutputLayout &layout, const QString &primary);
bool layoutFromJson(const QString &json, OutputLayout *layout, QString *primary);

}

#endif // OUTPUTTYPES_H
