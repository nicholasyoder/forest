// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANEL_H
#define PANEL_H

#include <QBoxLayout>
#include <QFrame>
#include <QList>
#include <QMenu>
#include <QSettings>

#include "autohidemanager.h"
#include "geometrymanager.h"
#include "panelconfig.h"
#include "panelpluginterface.h"

class panelQFrame : public QFrame
{
    Q_OBJECT

public:
    panelQFrame(){}

signals:
    void resized();

protected:
    void resizeEvent(QResizeEvent*){emit resized();}
};

// Can hold widgets at their sizeHint(): size policies can't, as a min-width from the theme overrides them.
class PanelLayout : public QHBoxLayout
{
public:
    void addFixedWidget(QWidget *widget){
        addChildWidget(widget);
        addItem(new FixedItem(widget));
    }

private:
    class FixedItem : public QWidgetItem
    {
    public:
        explicit FixedItem(QWidget *widget) : QWidgetItem(widget) {}
        QSize minimumSize() const override { return {sizeHint().width(), QWidgetItem::minimumSize().height()}; }
    };
};

// An applet or built-in item to show, from Panel.conf and the applet's metadata.
struct PanelItem {
    QString name;
    QString id;
    QString displayName;
    bool hasSettings = false;
    bool shrink = false;
    PanelAppletFactory *factory = nullptr; // null for built-in items
};

// One panel: its window, items and context menu. Owned by PanelHost.
class Panel : public QWidget
{
    Q_OBJECT

public:
    Panel(const QString &id, ToplevelTracker *toplevel_tracker, AppIndex *app_index);
    ~Panel();

    const QString &id() const { return panel_id; }
    Qt::Edge edge() const { return geometry_manager->edge(); }

    // settings is in the panel's group.
    void apply_settings(const QSettings &settings, Qt::Edge edge);
    void remove_all_except(const QList<PanelItem> &items);
    // Creates the missing items and puts all in order. Call remove_all_except() first.
    void set_items(const QList<PanelItem> &items);
    void reload_applet(const QString &id);

    // Contents that don't fit are squeezed, rather than making the window wider than the screen.
    QSize minimumSizeHint() const override { return {0, QWidget::minimumSizeHint().height()}; }

protected:
    void mouseReleaseEvent(QMouseEvent *event) override;

private slots:
    void showsettings();
    void update_panel_size();

private:
    struct LoadedItem {
        PanelItem info;
        PanelApplet *applet = nullptr; // null for built-in items
        QWidget *widget = nullptr;
    };

    LoadedItem create_item(const PanelItem &info);
    void destroy_item(const LoadedItem &item);
    const LoadedItem *itemForWidget(const QWidget *widget) const;
    void showContextMenu(QWidget *clicked);
    void update_alignment();
    void update_extent();

    QString panel_id;
    ToplevelTracker *toplevel_tracker = nullptr;
    AppIndex *app_index = nullptr;
    QVBoxLayout *vlayout = nullptr;
    PanelLayout *wlayout = nullptr; // with a spacer on each end, for the alignment
    Qt::Alignment alignment = Qt::AlignHCenter;
    bool fit_contents = false;
    QList<LoadedItem> loaded_items;
    QMenu *context_menu = nullptr;
    AutoHideManager *autohide_manager = nullptr;
    GeometryManager *geometry_manager = nullptr;
    panelQFrame *pframe = nullptr;
};

#endif // PANEL_H
