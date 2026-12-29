// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELHOST_H
#define PANELHOST_H

#include <QList>
#include <QObject>
#include <QSet>
#include <QSettings>

#include "app_plugin_interface.h"
#include "panel.h"

class AppIndex;
class ToplevelTracker;

// Shows a Panel for each one in Panel.conf, and owns what they share.
class PanelHost : public QObject, app_plugin_interface
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.panel")
    Q_PLUGIN_METADATA(IID FOREST_APP_PLUGIN_IID)
    Q_INTERFACES(app_plugin_interface)

public:
    PanelHost();
    ~PanelHost();

    void setupPlug() override;
    const QList<Panel *> &panels() const { return shown_panels; }
    void set_themes_dir(const QString &dir) { themes_dir = dir; }
    void reload_stylesheets();

public slots:
    // Applies Panel.conf, touching only what changed.
    Q_SCRIPTABLE void reload();
    Q_SCRIPTABLE void reloadapplet(const QString &id);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void handle_screen_change();
    // Loads the applets' factories. Adds single-instance ones to used_singles, and skips those already in it.
    QList<PanelItem> resolve_items(const QList<panelconfig::PluginEntry> &entries, QSet<QString> &used_singles) const;

    QString themes_dir;
    QSettings *settings = new QSettings("Forest", "Panel", this);
    ToplevelTracker *toplevel_tracker = nullptr;
    AppIndex *app_index = nullptr;
    QList<Panel *> shown_panels; // in Panel.conf's order
};

#endif // PANELHOST_H
