// SPDX-License-Identifier: LGPL-3.0-or-later

#include "taskbarmodel.h"

#include "appindex.h"
#include "execcommand.h"
#include "taskbarconfig.h"
#include "taskbarwindow.h"

#include <QDir>
#include <QFileInfo>
#include <QSet>

#include <algorithm>

namespace {

const QLatin1String desktopSuffix(".desktop");
const QLatin1String unmatchedPrefix("app:");

bool isPath(const QString &key)
{
    return key.startsWith(QLatin1Char('/'));
}

} // namespace

TaskbarModel::TaskbarModel(AppIndex *apps, QObject *parent)
    : QObject(parent), m_apps(apps), m_settings(QStringLiteral("Forest"), QStringLiteral("Taskbar"))
{
    connect(m_apps, &AppIndex::changed, this, &TaskbarModel::reloadPins);

    m_reloadTimer.setSingleShot(true);
    m_reloadTimer.setInterval(50);
    connect(&m_reloadTimer, &QTimer::timeout, this, &TaskbarModel::reloadPins);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_reloadTimer, qOverload<>(&QTimer::start));

    QDir().mkpath(QFileInfo(m_settings.fileName()).path()); // so it can be watched
    applyPins(readPins());
}

void TaskbarModel::addWindow(TaskbarWindow *window)
{
    connect(window, &TaskbarWindow::changed, this, [this, window] { updateWindow(window); });
    connect(window, &TaskbarWindow::closed, this, [this, window] {
        window->disconnect(this);
        removeWindow(window);
    });
    connect(window, &QObject::destroyed, this, [this, window] { removeWindow(window); });
    updateWindow(window);
}

void TaskbarModel::updateWindow(TaskbarWindow *window)
{
    if (!window->isReady())
        return;

    auto it = std::find_if(m_windows.begin(), m_windows.end(),
                           [window](const Window &w) { return w.window == window; });
    const bool added = it == m_windows.end();
    if (added) {
        m_windows.append(Window{window, {}, {}, false, 0});
        it = m_windows.end() - 1;
    }

    const bool activated = window->isActivated();
    if (activated && !it->activated)
        it->lastUsed = ++m_useCount;
    it->activated = activated;

    if (added || it->appId != window->appId()) {
        it->appId = window->appId();
        regroup();
    }
    emit changed();
}

void TaskbarModel::removeWindow(TaskbarWindow *window)
{
    if (m_windows.removeIf([window](const Window &w) { return w.window == window; }) == 0)
        return;
    regroup();
    emit changed();
}

void TaskbarModel::regroup()
{
    const QList<Window> before = m_windows;
    QSet<QString> used;
    for (Window &w : m_windows) {
        w.key = keyForAppId(w.appId);
        used.insert(w.key);
    }

    // An app whose windows all got a new key hands its place on to that key.
    QStringList order;
    for (const QString &key : std::as_const(m_openOrder)) {
        if (used.contains(key)) {
            order.append(key);
            continue;
        }
        for (qsizetype i = 0; i < before.size(); ++i) {
            if (before.at(i).key == key && !m_openOrder.contains(m_windows.at(i).key))
                order.append(m_windows.at(i).key);
        }
    }
    for (const Window &w : std::as_const(m_windows))
        order.append(w.key);
    order.removeDuplicates();
    m_openOrder = order;
}

QString TaskbarModel::keyForAppId(const QString &appId) const
{
    const QString installed = m_apps->findDesktopId(appId);
    if (m_pins.contains(installed))
        return installed;

    // Path pins aren't in the AppIndex. An exact match beats an unpinned
    // installed app; the command name is only a guess, so it has to be unique.
    const QString bare = appId.endsWith(desktopSuffix) ? appId.chopped(desktopSuffix.size()) : appId;
    const auto matches = [&](const QString &name) {
        return !name.isEmpty()
            && (name.compare(appId, Qt::CaseInsensitive) == 0 || name.compare(bare, Qt::CaseInsensitive) == 0);
    };
    QStringList byCommand;
    for (const QString &pin : m_pins) {
        const auto file = m_pathPins.constFind(pin);
        if (file == m_pathPins.cend())
            continue;
        if (matches(QFileInfo(pin).completeBaseName())
            || matches(file->value(QStringLiteral("StartupWMClass")).toString()))
            return pin;
        if (matches(appindex::commandName(file->expandExecString())))
            byCommand.append(pin);
    }
    if (!installed.isEmpty())
        return installed;
    return byCommand.size() == 1 ? byCommand.first() : unmatchedPrefix + appId;
}

QStringList TaskbarModel::appKeys() const
{
    QStringList keys;
    for (const QString &pin : m_pins) {
        if (desktopFile(pin).isValid())
            keys.append(pin);
    }
    for (const QString &key : m_openOrder) {
        if (!isPinned(key))
            keys.append(key);
    }
    return keys;
}

XdgDesktopFile TaskbarModel::desktopFile(const QString &key) const
{
    if (isPath(key))
        return m_pathPins.value(key);
    const AppEntry *entry = m_apps->app(key);
    return entry ? entry->file : XdgDesktopFile();
}

QIcon TaskbarModel::icon(const QString &key) const
{
    if (key.startsWith(unmatchedPrefix))
        return m_apps->iconForAppId(key.sliced(unmatchedPrefix.size()));
    return desktopFile(key).icon(QIcon::fromTheme(QStringLiteral("application-x-executable")));
}

QString TaskbarModel::resolvePin(const QString &app) const
{
    if (!isPath(app))
        return m_apps->app(app) ? app : QString();
    if (!app.endsWith(desktopSuffix))
        return {};
    // Desktop icons are often symlinks to the installed file.
    for (const QString &path : {app, QFileInfo(app).canonicalFilePath()}) {
        const QString id = path.isEmpty() ? QString() : XdgDesktopFile::id(path);
        if (m_apps->app(id))
            return id;
    }
    XdgDesktopFile file;
    return file.load(app) && file.isValid() ? QDir::cleanPath(app) : QString();
}

bool TaskbarModel::pin(const QString &app)
{
    const QString key = resolvePin(app);
    if (key.isEmpty())
        return false;
    QStringList pins = readPins();
    if (!pins.contains(key))
        pins.append(key);
    savePins(pins);
    return true;
}

bool TaskbarModel::pinBefore(const QString &app, const QString &before)
{
    const QString key = resolvePin(app);
    if (key.isEmpty())
        return false;
    QStringList pins = readPins();
    if (key != before) {
        pins.removeAll(key);
        const qsizetype index = pins.indexOf(before);
        pins.insert(index < 0 ? pins.size() : index, key);
    }
    savePins(pins);
    return true;
}

void TaskbarModel::unpin(const QString &key)
{
    QStringList pins = readPins();
    pins.removeAll(key);
    savePins(pins);
}

void TaskbarModel::moveApp(const QString &key, const QString &target)
{
    if (isPinned(key) != isPinned(target))
        return;
    if (!isPinned(key)) {
        moveOpenApp(key, target);
        return;
    }
    QStringList pins = readPins();
    const qsizetype from = pins.indexOf(key);
    const qsizetype to = pins.indexOf(target);
    if (from < 0 || to < 0 || from == to)
        return;
    pins.move(from, to);
    savePins(pins);
}

void TaskbarModel::moveOpenApp(const QString &key, const QString &target)
{
    const qsizetype from = m_openOrder.indexOf(key);
    const qsizetype to = m_openOrder.indexOf(target);
    if (from < 0 || to < 0 || from == to)
        return;
    m_openOrder.move(from, to);
    emit changed();
}

void TaskbarModel::moveWindow(TaskbarWindow *window, TaskbarWindow *target)
{
    const auto indexOf = [this](TaskbarWindow *wanted) {
        return std::find_if(m_windows.cbegin(), m_windows.cend(),
                            [wanted](const Window &w) { return w.window == wanted; }) - m_windows.cbegin();
    };
    const qsizetype from = indexOf(window);
    const qsizetype to = indexOf(target);
    if (from == m_windows.size() || to == m_windows.size() || from == to)
        return;
    m_windows.move(from, to);
    emit changed();
}

void TaskbarModel::reloadPins()
{
    applyPins(readPins());
}

QStringList TaskbarModel::readPins()
{
    m_settings.sync(); // picks up other processes' changes
    return taskbarconfig::readPins(m_settings);
}

void TaskbarModel::savePins(const QStringList &pins)
{
    if (pins != taskbarconfig::readPins(m_settings)) {
        taskbarconfig::writePins(m_settings, pins);
        m_settings.sync();
    }
    applyPins(pins);
}

void TaskbarModel::applyPins(const QStringList &pins)
{
    m_pins = pins;
    m_pathPins.clear();
    // Directories, since QSettings and most editors replace files on save.
    QStringList dirs{QFileInfo(m_settings.fileName()).path()};
    for (const QString &pin : pins) {
        if (!isPath(pin))
            continue;
        XdgDesktopFile file;
        if (file.load(pin) && file.isValid())
            m_pathPins.insert(pin, file);
        dirs.append(QFileInfo(pin).path());
    }

    dirs.removeDuplicates();
    dirs.removeIf([](const QString &dir) { return !QFileInfo::exists(dir); });
    const QStringList watched = m_watcher.directories();
    for (const QString &dir : watched) {
        if (!dirs.contains(dir))
            m_watcher.removePath(dir);
    }
    for (const QString &dir : std::as_const(dirs)) {
        if (!watched.contains(dir))
            m_watcher.addPath(dir);
    }

    regroup();
    emit appsChanged();
    emit changed();
}
