// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef FOREST_PLUGINLOADER_H
#define FOREST_PLUGINLOADER_H

#include <QJsonObject>
#include <QLatin1String>
#include <QPluginLoader>
#include <QString>
#include <optional>

namespace pluginloader {

// Reads plugin MetaData without dlopen()ing the module, verifying its IID matches expectedIid.
inline std::optional<QJsonObject> readMetadata(const QString &path, QLatin1String expectedIid,
                                               QString *errorOut = nullptr)
{
    QPluginLoader loader(path);
    const QJsonObject root = loader.metaData();
    if (root.isEmpty()) {
        if (errorOut)
            *errorOut = loader.errorString().isEmpty()
                ? QStringLiteral("No plugin metadata")
                : loader.errorString();
        return std::nullopt;
    }
    const QString iid = root.value(QStringLiteral("IID")).toString();
    if (iid != expectedIid) {
        if (errorOut)
            *errorOut = QStringLiteral("IID mismatch: expected %1, got %2").arg(expectedIid, iid);
        return std::nullopt;
    }
    return root.value(QStringLiteral("MetaData")).toObject();
}

// Loads a plugin singleton after verifying its IID in metadata (avoids dlopen on mismatches).
// QPluginLoader keeps the module and root instance alive after the loader object goes out of scope.
template <typename Interface>
Interface *load(const QString &path, QLatin1String expectedIid,
                QString *errorOut = nullptr, QJsonObject *metaOut = nullptr)
{
    QPluginLoader loader(path);
    const QJsonObject root = loader.metaData();
    if (root.isEmpty()) {
        if (errorOut)
            *errorOut = loader.errorString().isEmpty()
                ? QStringLiteral("No plugin metadata")
                : loader.errorString();
        return nullptr;
    }
    const QString iid = root.value(QStringLiteral("IID")).toString();
    if (iid != expectedIid) {
        if (errorOut)
            *errorOut = QStringLiteral("IID mismatch: expected %1, got %2").arg(expectedIid, iid);
        return nullptr;
    }
    QObject *instance = loader.instance();
    if (!instance) {
        if (errorOut)
            *errorOut = loader.errorString();
        return nullptr;
    }
    Interface *iface = qobject_cast<Interface *>(instance);
    if (!iface) {
        if (errorOut)
            *errorOut = QStringLiteral("Plugin does not implement %1").arg(expectedIid);
        return nullptr;
    }
    if (metaOut)
        *metaOut = root.value(QStringLiteral("MetaData")).toObject();
    return iface;
}

} // namespace pluginloader

#endif // FOREST_PLUGINLOADER_H
