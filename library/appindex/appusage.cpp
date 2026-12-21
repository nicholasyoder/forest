// SPDX-License-Identifier: LGPL-3.0-or-later

#include "appusage.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#include <cmath>
#include <limits>

namespace {

constexpr double kHalfLife = 14 * 24 * 60 * 60; // seconds
constexpr int kSaveDelayMs = 10000;
// An app can be missing briefly while it's being updated, or come back.
constexpr qint64 kKeepUninstalled = 60 * 24 * 60 * 60; // seconds

QString defaultPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation)
        + QStringLiteral("/forest/app-usage");
}

} // namespace

AppUsage::AppUsage(QObject *parent) : AppUsage(defaultPath(), parent) {}

AppUsage::AppUsage(const QString &path, QObject *parent) : QObject(parent), m_path(path)
{
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(kSaveDelayMs);
    connect(&m_saveTimer, &QTimer::timeout, this, &AppUsage::flush);
    // Plugin-owned instances may outlive the event loop or never be destroyed.
    if (qApp)
        connect(qApp, &QCoreApplication::aboutToQuit, this, &AppUsage::flush);
    load();
}

AppUsage::~AppUsage()
{
    flush();
}

double AppUsage::rank(const QString &id) const
{
    const auto it = m_entries.constFind(id);
    return it == m_entries.cend() ? -std::numeric_limits<double>::infinity() : it->rank;
}

void AppUsage::recordLaunch(const QString &id, const QDateTime &when)
{
    const Entry old = m_entries.value(id);
    const qint64 now = when.toSecsSinceEpoch();
    const double age = std::max<qint64>(0, now - old.last); // the clock may have gone back
    set(id, old.score * std::exp2(-age / kHalfLife) + 1, now);
    changed();
}

void AppUsage::setScore(const QString &id, double score, const QDateTime &when)
{
    set(id, score, when.toSecsSinceEpoch());
    changed();
}

void AppUsage::prune(const QSet<QString> &installed, const QDateTime &now)
{
    const qint64 oldest = now.toSecsSinceEpoch() - kKeepUninstalled;
    const auto removed = m_entries.removeIf([&](const auto &it) {
        return it.value().last < oldest && !installed.contains(it.key());
    });
    if (removed > 0)
        changed();
}

// Scores decay at the same rate, so log2(score now) differs from this by the
// same amount for every app: the order never needs recomputing.
void AppUsage::set(const QString &id, double score, qint64 last)
{
    if (id.isEmpty() || !std::isfinite(score) || score <= 0)
        return;
    m_entries.insert(id, {score, last, std::log2(score) + last / kHalfLife});
}

void AppUsage::changed()
{
    m_dirty = true;
    if (!m_saveTimer.isActive())
        m_saveTimer.start();
}

void AppUsage::load()
{
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    for (auto it = root.begin(); it != root.end(); ++it) {
        const QJsonObject entry = it.value().toObject();
        set(it.key(), entry.value(QLatin1String("score")).toDouble(), entry.value(QLatin1String("last")).toInteger());
    }
}

bool AppUsage::flush()
{
    m_saveTimer.stop();
    if (!m_dirty)
        return true;

    QJsonObject root;
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it)
        root.insert(it.key(), QJsonObject{{QStringLiteral("score"), it->score}, {QStringLiteral("last"), it->last}});

    QDir().mkpath(QFileInfo(m_path).path());
    QSaveFile file(m_path);
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(root).toJson()) < 0 || !file.commit()) {
        qWarning() << "Failed to save" << m_path << file.errorString();
        return false;
    }
    m_dirty = false;
    return true;
}
