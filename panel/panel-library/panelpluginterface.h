// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELPLUGINTERFACE_H
#define PANELPLUGINTERFACE_H

#include <QCursor>
#include <QGuiApplication>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QScreen>
#include <QString>
#include <QWidget>

class AppIndex;
class QMenu;
class ToplevelTracker;

// Passed to PanelAppletFactory::create() for each configured applet instance.
struct PanelAppletContext
{
    QString instanceId;
    Qt::Edge panelEdge = Qt::BottomEdge;
    Qt::Orientation orientation = Qt::Horizontal;
    // Host-owned; non-owning pointer shared by applets that track windows/workspaces.
    ToplevelTracker *toplevelTracker = nullptr;
    // Host-owned index of installed applications.
    AppIndex *appIndex = nullptr;
    // Panel UI scale (1.0 = 100%) for sizes set in C++.
    qreal panelScale = 1.0;
};

// One live instance of a panel applet, created per Panel.conf entry.
// Ownership contract: the host owns the PanelApplet and deletes it on removal
// or panel reload; anything the applet creates (timers, helpers, unparented
// popups) must be parented to it or deleted in its destructor.
class PanelApplet
{
public:
    virtual ~PanelApplet() = default;

    // Root widget placed into the panel's box layout (owned by this applet).
    virtual QWidget *widget() = 0;

    // Called after the applet's settings page saves.
    virtual void reloadSettings() {}

    // Called when the panel's edge or orientation changes.
    virtual void onPanelEdgeChanged(Qt::Edge edge, Qt::Orientation orientation)
    {
        Q_UNUSED(edge);
        Q_UNUSED(orientation);
    }

    // Called when the panel's UI scale changes (1.0 = 100%).
    virtual void onPanelScaleChanged(qreal scale)
    {
        Q_UNUSED(scale);
    }

    // Called by the host right before showing the applet's context menu.
    // `target` is the child widget under the cursor (or widget()).
    // Parent newly created actions to `menu` so they clean up on next show.
    virtual void populateContextMenu(QMenu *menu, QWidget *target)
    {
        Q_UNUSED(menu);
        Q_UNUSED(target);
    }

    // Optional widget to anchor the context menu on (e.g. a clicked child button).
    // Null uses the host default (widget() for normal applets, pointer for shrink applets).
    virtual QWidget *contextMenuAnchor(QWidget *target)
    {
        Q_UNUSED(target);
        return nullptr;
    }
};

// Plugin singleton loaded via QPluginLoader::instance(); creates independent
// PanelApplet instances per Panel.conf entry. Applet metadata lives in
// Q_PLUGIN_METADATA's FILE, readable without dlopen:
// {"name": "Clock", "settings": true, "multiple": true, "shrink": true}
// "settings": has a <applet>-settings module. "multiple": can be added more than once, so it must
// keep its settings in panelconfig::instanceSettings(). "shrink": gets shorter, down to
// minimumSizeHint(), when the panel is full; the others always keep their sizeHint().
class PanelAppletFactory
{
public:
    virtual ~PanelAppletFactory() = default;

    virtual PanelApplet *create(const PanelAppletContext &context, QWidget *parent = nullptr) = 0;
};

// Picks the best live applet instance for a global D-Bus trigger (e.g. hotkey):
// cursor screen, then primary screen, then first live instance.
template <typename AppletWidget>
AppletWidget *pickPanelAppletTarget(const QList<QPointer<AppletWidget>> &instances)
{
    AppletWidget *first = nullptr;
    AppletWidget *primaryMatch = nullptr;
    QScreen *cursorScreen = QGuiApplication::screenAt(QCursor::pos());
    QScreen *primaryScreen = QGuiApplication::primaryScreen();

    for (const QPointer<AppletWidget> &inst : instances) {
        if (!inst)
            continue;
        if (!first)
            first = inst;
        QScreen *screen = inst->screen();
        if (cursorScreen && screen == cursorScreen)
            return inst;
        if (!primaryMatch && primaryScreen && screen == primaryScreen)
            primaryMatch = inst;
    }
    return primaryMatch ? primaryMatch : first;
}

#define FOREST_PANEL_APPLET_FACTORY_IID "forest.panel.applet.factory/5"

QT_BEGIN_NAMESPACE
Q_DECLARE_INTERFACE(PanelAppletFactory, FOREST_PANEL_APPLET_FACTORY_IID)
QT_END_NAMESPACE

#endif // PANELPLUGINTERFACE_H
