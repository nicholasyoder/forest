// SPDX-License-Identifier: LGPL-3.0-or-later

#include "quicklaunch.h"
#include "quicklaunchconfig.h"
#include "forestbus.h"
#include "xdgactivation.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMenu>
#include <QMimeData>
#include <QUrl>

quicklaunch::quicklaunch(QuicklaunchFactory *factory, const PanelAppletContext &context, QWidget *parent)
    : QWidget(parent), m_factory(factory)
{
    XdgActivation::instance(); // binds asynchronously; must be ready by the first launch

    basehlayout = new QBoxLayout(
        context.orientation == Qt::Vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight, this);
    basehlayout->setContentsMargins(QMargins(0, 0, 0, 0));
    basehlayout->setSpacing(0);
    setAcceptDrops(true);

    settings = new QSettings(QStringLiteral("Forest"), QStringLiteral("Quicklaunch"), this);
    loadlaunchers();
}

quicklaunch::~quicklaunch()
{
    if (m_factory)
        m_factory->unregisterInstance(this);
}

void quicklaunch::onPanelEdgeChanged(Qt::Edge, Qt::Orientation orientation)
{
    if (basehlayout)
        basehlayout->setDirection(orientation == Qt::Vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
}

launcher *quicklaunch::launcherForWidget(QWidget *target) const
{
    if (!target)
        return nullptr;
    for (launcher *l : launcherlist) {
        if (target == l || l->isAncestorOf(target))
            return l;
    }
    return nullptr;
}

QWidget *quicklaunch::contextMenuAnchor(QWidget *target)
{
    return launcherForWidget(target);
}

void quicklaunch::populateContextMenu(QMenu *menu, QWidget *target)
{
    launcher *l = launcherForWidget(target);
    if (!l)
        return;
    menu->addSeparator();
    QPointer<launcher> targetLauncher(l);
    menu->addAction(QIcon::fromTheme(QStringLiteral("remove")), tr("Remove Launcher"), this,
                    [this, targetLauncher] {
        if (targetLauncher)
            removelauncher(targetLauncher);
    });
}

void quicklaunch::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        bool hasurl = true;
        for (const QUrl &url : event->mimeData()->urls()) {
            if (!url.isLocalFile() || !url.toLocalFile().endsWith(QLatin1String(".desktop")))
                hasurl = false;
        }
        if (hasurl)
            event->acceptProposedAction();
    }
}

void quicklaunch::dropEvent(QDropEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        settings->sync();
        QStringList paths = quicklaunchconfig::readLaunchers(*settings);
        for (const QUrl &url : event->mimeData()->urls()) {
            if (url.isLocalFile())
                paths.append(url.toLocalFile());
        }
        quicklaunchconfig::writeLaunchers(*settings, paths);
        settings->sync();

        event->acceptProposedAction();
        reloadlaunchers();
        if (m_factory)
            m_factory->notifyLaunchersChanged(this);
    }
}

void quicklaunch::reloadlaunchers()
{
    launcherlist.clear();

    QLayoutItem *child;
    while ((child = basehlayout->takeAt(0)) != nullptr) {
        delete child->widget();
        delete child;
    }
    loadlaunchers();
}

void quicklaunch::movelauncher(launcher *l, bool up)
{
    int index = basehlayout->indexOf(l);
    int listindex = launcherlist.indexOf(l);

    if (up) {
        if (index != 0) {
            QLayoutItem *item = basehlayout->takeAt(index);
            basehlayout->insertWidget(index - 1, item->widget());
            delete item;
            launcherlist.move(listindex, listindex - 1);
        }
    } else {
        if (index != basehlayout->count() - 1) {
            QLayoutItem *item = basehlayout->takeAt(index);
            basehlayout->insertWidget(index + 1, item->widget());
            delete item;
            launcherlist.move(listindex, listindex + 1);
        }
    }
}

void quicklaunch::savelaunchermove()
{
    QStringList paths;
    paths.reserve(launcherlist.count());
    for (int c = 0; c < launcherlist.count(); c++) {
        launcherlist.at(c)->lnum = c;
        paths.append(launcherlist.at(c)->dfilepath);
    }
    quicklaunchconfig::writeLaunchers(*settings, paths);
    settings->sync();
    if (m_factory)
        m_factory->notifyLaunchersChanged(this);
}

void quicklaunch::loadlaunchers()
{
    settings->sync();
    int c = 0;
    for (const QString &path : quicklaunchconfig::readLaunchers(*settings)) {
        auto *launch = new launcher(c, path);
        connect(launch, &launcher::moved, this, &quicklaunch::movelauncher);
        connect(launch, &launcher::movefinished, this, &quicklaunch::savelaunchermove);
        basehlayout->addWidget(launch);
        launcherlist.append(launch);
        c++;
    }
}

void quicklaunch::removelauncher(launcher *target)
{
    const int index = launcherlist.indexOf(target);
    if (index < 0)
        return;
    launcherlist.removeAt(index);
    basehlayout->removeWidget(target);
    target->close();
    delete target;
    savelaunchermove();
}

QuicklaunchFactory::~QuicklaunchFactory()
{
    if (m_dbusRegistered) {
        QDBusConnection::sessionBus().unregisterObject(QLatin1String(forestbus::quicklaunch.path));
        m_dbusRegistered = false;
    }
}

PanelApplet *QuicklaunchFactory::create(const PanelAppletContext &context, QWidget *parent)
{
    auto *applet = new quicklaunch(this, context, parent);
    m_instances.append(applet);
    syncDbusRegistration();
    return applet;
}

void QuicklaunchFactory::unregisterInstance(quicklaunch *instance)
{
    m_instances.removeAll(instance);
    m_instances.removeAll(nullptr);
    syncDbusRegistration();
}

void QuicklaunchFactory::notifyLaunchersChanged(quicklaunch *origin)
{
    for (const QPointer<quicklaunch> &inst : std::as_const(m_instances)) {
        if (inst && inst != origin)
            inst->reloadlaunchers();
    }
}

void QuicklaunchFactory::addlauncher(QString desktopfilepath)
{
    QSettings settings(QStringLiteral("Forest"), QStringLiteral("Quicklaunch"));
    settings.sync();
    QStringList paths = quicklaunchconfig::readLaunchers(settings);
    paths.append(desktopfilepath);
    quicklaunchconfig::writeLaunchers(settings, paths);
    settings.sync();
    notifyLaunchersChanged(nullptr);
}

void QuicklaunchFactory::syncDbusRegistration()
{
    const bool needObject = !m_instances.isEmpty();
    if (needObject && !m_dbusRegistered) {
        if (QDBusConnection::sessionBus().registerObject(
                QLatin1String(forestbus::quicklaunch.path), this, QDBusConnection::ExportScriptableSlots)) {
            m_dbusRegistered = true;
        } else {
            qCritical() << "Failed to register" << forestbus::quicklaunch.path
                        << "on DBus:" << QDBusConnection::sessionBus().lastError().message();
        }
    } else if (!needObject && m_dbusRegistered) {
        QDBusConnection::sessionBus().unregisterObject(QLatin1String(forestbus::quicklaunch.path));
        m_dbusRegistered = false;
    }
}
