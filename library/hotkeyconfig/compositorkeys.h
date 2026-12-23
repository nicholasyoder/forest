// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef COMPOSITORKEYS_H
#define COMPOSITORKEYS_H

#include <QByteArray>
#include <QList>
#include <QString>

#include <optional>

// Hotkeys the compositor handles itself (window snapping, workspaces, ...), as
// described by <datadir>/compositor-keybindings/*.json. Biome ships one; see its
// architecture-notes "Configurable built-ins" for the format.
namespace compositorkeys {

struct Action {
    QString id;
    QString description;
    QString defaultTrigger; // empty = unbound
    QString trigger;        // in effect; empty = unbound

    bool customized() const { return trigger != defaultTrigger; }
};

struct Reserved {
    QString description;
    QString trigger;
};

struct Keybindings {
    QString service; // bus name owned while the compositor runs
    QString configFile;
    QString dropinDir;
    QString group;
    QList<Action> actions;
    QList<Reserved> reserved; // fixed, can't be rebound
};

// Parses a description, its config paths resolved against `configHome`;
// nullopt if malformed. Triggers are the defaults until readTriggers().
std::optional<Keybindings> parse(const QByteArray &json, const QString &configHome);
// Applies the drop-ins (to the defaults too) and the user's config.
void readTriggers(Keybindings &keys);
// The running compositor's, or nullopt if it doesn't provide any.
std::optional<Keybindings> load();

// Writes one override; the default removes it. False if the write failed.
bool setTrigger(const Keybindings &keys, const Action &action, const QString &trigger);

}

#endif // COMPOSITORKEYS_H
