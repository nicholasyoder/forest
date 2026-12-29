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
#include "panelanchor.h"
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
class PanelLayout : public QBoxLayout
{
public:
    PanelLayout() : QBoxLayout(LeftToRight) {}

    bool isVertical() const { return direction() == TopToBottom; }
    void addFixedWidget(QWidget *widget){
        addChildWidget(widget);
        addItem(new FixedItem(widget, this));
    }

private:
    class FixedItem : public QWidgetItem
    {
    public:
        FixedItem(QWidget *widget, const PanelLayout *layout) : QWidgetItem(widget), layout(layout) {}
        QSize minimumSize() const override
        {
            const QSize size = QWidgetItem::minimumSize();
            return layout->isVertical() ? QSize(size.width(), sizeHint().height()) : QSize(sizeHint().width(), size.height());
        }

    private:
        const PanelLayout *layout;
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
    Panel(const QString &id, ToplevelTracker *toplevel_tracker, AppIndex *app_index,
          const QString &themes_dir = QString());
    ~Panel();

    const QString &id() const { return panel_id; }
    Qt::Edge edge() const { return geometry_manager->edge(); }

    // settings is in the panel's group.
    void apply_settings(const QSettings &settings, Qt::Edge edge);
    void unmap();
    void handle_screen_change();
    void reload_stylesheet();
    void remove_all_except(const QList<PanelItem> &items);
    // Creates the missing items and puts all in order. Call remove_all_except() first.
    void set_items(const QList<PanelItem> &items);
    void reload_applet(const QString &id);

    // Contents that don't fit are squeezed, rather than making the window longer than the screen.
    QSize minimumSizeHint() const override;

protected:
    bool event(QEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private slots:
    void showsettings();
    void update_panel_size();
    void update_extent();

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
    bool is_vertical() const { return panelOrientation(edge()) == Qt::Vertical; }
    int desired_thickness() const;
    void apply_orientation();
    void apply_scale(bool force_stylesheet);
    Qt::Alignment frame_alignment() const;
    void update_alignment();

    QString panel_id;
    QString themes_dir;
    ToplevelTracker *toplevel_tracker = nullptr;
    AppIndex *app_index = nullptr;
    QVBoxLayout *vlayout = nullptr;
    PanelLayout *wlayout = nullptr; // with a spacer on each end, for the alignment
    enum class Align { Start, Center, End };
    Align alignment = Align::Center;
    bool fit_contents = false;
    std::optional<int> own_size;
    std::optional<int> own_text_size;
    panelconfig::PanelScale panel_scale;
    QString applied_stylesheet;
    QList<LoadedItem> loaded_items;
    QMenu *context_menu = nullptr;
    AutoHideManager *autohide_manager = nullptr;
    GeometryManager *geometry_manager = nullptr;
    panelQFrame *pframe = nullptr;
};

#endif // PANEL_H
