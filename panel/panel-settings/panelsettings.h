// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELSETTINGS_H
#define PANELSETTINGS_H

#include <QEvent>
#include <QHash>
#include <QStyledItemDelegate>
#include <QToolButton>

#include "listwidget.h"
#include "settings_plugin_interface.h"

class QMenu;
class QPushButton;

// Emits reordered() whenever QListWidget items are reordered via drag and drop.
class ReorderListener : public QObject {
    Q_OBJECT
public:
    explicit ReorderListener(QListWidget *list_widget)
        : QObject(list_widget), parent_list_widget(list_widget) {}

    bool eventFilter(QObject *object, QEvent *event) override {
        Q_UNUSED(object);
        if (event->type() == QEvent::ChildAdded) {
            last_items = parent_list_widget->findItems(QStringLiteral("*"), Qt::MatchWildcard);
        } else if (event->type() == QEvent::ChildRemoved) {
            const QList<QListWidgetItem*> items =
                parent_list_widget->findItems(QStringLiteral("*"), Qt::MatchWildcard);
            if (last_items != items) {
                last_items = items;
                emit reordered();
            }
        }
        return false;
    }

signals:
    void reordered();

private:
    QListWidget *parent_list_widget = nullptr;
    QList<QListWidgetItem*> last_items;
};

// Paints right-aligned Settings (optional) and Remove buttons on each applet row.
class AppletDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    static constexpr int SettingsPathRole = Qt::UserRole + 1;
    static constexpr int AppletNameRole   = Qt::UserRole + 2;
    static constexpr int InstanceIdRole   = Qt::UserRole + 3;

    explicit AppletDelegate(QAbstractItemView *view);
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option, const QModelIndex &index) override;
    bool eventFilter(QObject *object, QEvent *event) override;
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index) override;

signals:
    void gearClicked(const QString &settings_path);
    void removeClicked(int row);

private:
    enum class Action { None, Settings, Remove };

    static bool show_gear(const QModelIndex &index);
    QSize button_size() const;
    QRect remove_rect(const QRect &row) const;
    QRect gear_rect(const QRect &row) const;
    Action hit_test(const QModelIndex &index, const QRect &row, const QPoint &pos) const;
    void draw_button(QPainter *painter, const QRect &rect, const QIcon &icon, bool is_hovered, bool is_pressed) const;

    QAbstractItemView *view = nullptr;
    // Never shown: lets the app style (and QSS #appletSettingsButton) draw the action buttons.
    QToolButton *style_source = nullptr;
    QIcon gear_icon;
    QIcon remove_icon;
    QPersistentModelIndex hovered_row, pressed_row, click_row;
    Action hovered_action = Action::None;
    Action pressed_action = Action::None;
    Action click_action = Action::None;
};

class PanelSettings : public QObject, settings_plugin_interface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_SETTINGS_PLUGIN_IID FILE "panelsettings.json")
    Q_INTERFACES(settings_plugin_interface)

public:
    PanelSettings();

    QList<settings_page*> pages() override;

public slots:
    void load_applets();
    void set_applets();

private:
    struct AppletMeta {
        QString name;
        QString displayName;
        QString settingsPath;
    };

    void scan_catalog();
    void populate_add_menu();
    void add_applet(const QString &name);
    void remove_applet(int row);
    void append_row(const QString &name, const QString &id);
    void sync_applet_visibility();

    settings_page *panel_page = nullptr;
    ListWidget *applet_list_w = nullptr;
    ReorderListener *reorder_listener = nullptr;
    QPushButton *add_button = nullptr;
    QMenu *add_menu = nullptr;
    QHash<QString, AppletMeta> catalog;
};

#endif // PANELSETTINGS_H
