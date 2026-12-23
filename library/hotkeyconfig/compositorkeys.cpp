// SPDX-License-Identifier: LGPL-3.0-or-later

#include "compositorkeys.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>

namespace compositorkeys {

std::optional<Keybindings> parse(const QByteArray &json, const QString &configHome){
    const QJsonObject root = QJsonDocument::fromJson(json).object();
    const QString config = root.value(QLatin1String("config")).toString();
    Keybindings keys;
    keys.service = root.value(QLatin1String("service")).toString();
    keys.dropinDir = root.value(QLatin1String("dropins")).toString();
    keys.group = root.value(QLatin1String("group")).toString();
    if (keys.service.isEmpty() || keys.group.isEmpty() || config.isEmpty()
        || QDir::isAbsolutePath(config) || QDir::cleanPath(config).startsWith(QLatin1String("..")))
        return std::nullopt;
    keys.configFile = QDir(configHome).filePath(config);

    for (const QJsonValue &value : root.value(QLatin1String("actions")).toArray()){
        const QJsonObject object = value.toObject();
        Action action;
        action.id = object.value(QLatin1String("id")).toString();
        action.description = object.value(QLatin1String("description")).toString();
        action.defaultTrigger = object.value(QLatin1String("trigger")).toString();
        action.trigger = action.defaultTrigger;
        if (!action.id.isEmpty() && !action.description.isEmpty())
            keys.actions.append(action);
    }
    for (const QJsonValue &value : root.value(QLatin1String("reserved")).toArray()){
        const QJsonObject object = value.toObject();
        keys.reserved.append({object.value(QLatin1String("description")).toString(),
                              object.value(QLatin1String("trigger")).toString()});
    }
    if (keys.actions.isEmpty())
        return std::nullopt;
    return keys;
}

void readTriggers(Keybindings &keys){
    const auto apply = [&keys](const QString &file, bool isDefault){
        const QSettings settings(file, QSettings::IniFormat);
        for (Action &action : keys.actions){
            const QString key = keys.group + '/' + action.id;
            if (!settings.contains(key))
                continue;
            action.trigger = settings.value(key).toString().trimmed();
            if (isDefault)
                action.defaultTrigger = action.trigger;
        }
    };
    if (!keys.dropinDir.isEmpty()){
        const QDir dropins(keys.dropinDir);
        for (const QString &name : dropins.entryList({QStringLiteral("*.conf")}, QDir::Files, QDir::Name))
            apply(dropins.filePath(name), true);
    }
    apply(keys.configFile, false);
}

std::optional<Keybindings> load(){
    const QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    if (!bus)
        return std::nullopt;

    QSet<QString> seen; // a file in an earlier data dir hides later ones
    const QStringList dirs = QStandardPaths::locateAll(QStandardPaths::GenericDataLocation,
        QStringLiteral("compositor-keybindings"), QStandardPaths::LocateDirectory);
    for (const QString &path : dirs){
        const QDir dir(path);
        for (const QString &name : dir.entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)){
            if (seen.contains(name))
                continue;
            seen.insert(name);
            QFile file(dir.filePath(name));
            if (!file.open(QIODevice::ReadOnly))
                continue;
            auto keys = parse(file.readAll(),
                              QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation));
            if (!keys){
                qWarning() << "Ignoring malformed" << file.fileName();
                continue;
            }
            // Installed doesn't mean running.
            if (!bus->isServiceRegistered(keys->service))
                continue;
            readTriggers(*keys);
            return keys;
        }
    }
    return std::nullopt;
}

bool setTrigger(const Keybindings &keys, const Action &action, const QString &trigger){
    QSettings settings(keys.configFile, QSettings::IniFormat);
    const QString key = keys.group + '/' + action.id;
    if (trigger == action.defaultTrigger)
        settings.remove(key);
    else
        settings.setValue(key, trigger);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

}
