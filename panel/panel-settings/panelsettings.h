// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef PANELSETTINGS_H
#define PANELSETTINGS_H

#include <QEvent>
#include <QHash>
#include <QStyledItemDelegate>
#include <QToolButton>

#include "listwidget.h"
#include "panelconfig.h"
#include "settings_plugin_interface.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QMenu;
class QPushButton;
class QSlider;
class QTimer;
class SettingsBinder;

// Horizontal percent slider (min_size..max_size) with live throttled drag updates.
class PanelSizeSlider : public QWidget {
    Q_OBJECT
public:
    explicit PanelSizeSlider(const QString &sliderName, const QString &valueName, QWidget *parent = nullptr);

    int value() const;
    void setValue(int percent);

signals:
    void liveChanged(int percent);
    void committed(int percent);

protected:
    void hideEvent(QHideEvent *event) override;

private:
    void updateLabel(int percent);

    QSlider *slider = nullptr;
    QLabel *value_label = nullptr;
    QTimer *throttle = nullptr;
    int pending_value = -1;
    bool dragging = false;
};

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

// Paints right-aligned Settings (optional), Move and Remove (both can be turned off) buttons on each applet or panel row.
class AppletDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    static constexpr int HasSettingsRole = Qt::UserRole + 1;
    static constexpr int AppletNameRole   = Qt::UserRole + 2;
    static constexpr int InstanceIdRole   = Qt::UserRole + 3;

    explicit AppletDelegate(QAbstractItemView *view);
    void set_can_move(bool can_move);
    void set_can_remove(bool can_remove);
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    bool editorEvent(QEvent *event, QAbstractItemModel *model, const QStyleOptionViewItem &option, const QModelIndex &index) override;
    bool eventFilter(QObject *object, QEvent *event) override;
    bool helpEvent(QHelpEvent *event, QAbstractItemView *view, const QStyleOptionViewItem &option, const QModelIndex &index) override;

signals:
    void gearClicked(const QString &applet_id);
    void moveClicked(const QString &applet_id, const QPoint &global_pos);
    void removeClicked(int row);

private:
    enum class Action { None, Settings, Move, Remove };

    // Right to left.
    QList<Action> actions(const QModelIndex &index) const;
    QSize button_size() const;
    QRect button_rect(const QRect &row, int position) const;
    Action hit_test(const QModelIndex &index, const QRect &row, const QPoint &pos) const;
    void draw_button(QPainter *painter, const QRect &rect, const QIcon &icon, bool is_hovered, bool is_pressed) const;

    QAbstractItemView *view = nullptr;
    // Never shown: lets the app style (and QSS #appletSettingsButton) draw the action buttons.
    QToolButton *style_source = nullptr;
    bool can_move = false;
    bool can_remove = true;
    QIcon gear_icon;
    QIcon move_icon;
    QIcon remove_icon;
    QPersistentModelIndex hovered_row, pressed_row, click_row;
    Action hovered_action = Action::None;
    Action pressed_action = Action::None;
    Action click_action = Action::None;
};

// One panel's page. Owned by its settings_page.
class PanelPage : public QObject
{
    Q_OBJECT
public:
    PanelPage(settings_page *page, const QString &panel_id);

private:
    struct AppletMeta {
        QString displayName;
        bool hasSettings = false;
        bool multiple = false;
    };

    void scan_catalog();
    void load_applets();
    void load_sizes();
    // Refreshes what depends on the other panels.
    void update_panels();
    void write_size_live(const char *key, int percent);
    void save_size(QWidget *row, const char *key, std::optional<int> percent);
    void populate_add_menu();
    void add_applet(const QString &name);
    void show_move_menu(const QString &id, const QPoint &global_pos);
    void move_applet(const QString &id, const QString &to_panel);
    void confirm_remove(int row);
    void remove_applet(const QString &id);
    void append_row(const panelconfig::PluginEntry &entry);
    void update_titles();
    void update_alignment();
    QList<panelconfig::PluginEntry> listed_applets() const;
    void save_applets(const QStringList &removed_ids = {});

    settings_page *page;
    QString panel_id;
    SettingsBinder *binder = nullptr;
    QComboBox *position_select = nullptr;
    QComboBox *length_select = nullptr;
    QComboBox *alignment_select = nullptr;
    settings_widget *alignment_row = nullptr;
    QCheckBox *use_global_size = nullptr;
    PanelSizeSlider *size_slider = nullptr;
    QCheckBox *auto_text_size = nullptr;
    settings_widget *auto_text_row = nullptr;
    PanelSizeSlider *text_size_slider = nullptr;
    AppletDelegate *delegate = nullptr;
    ListWidget *applet_list_w = nullptr;
    ReorderListener *reorder_listener = nullptr;
    QMenu *add_menu = nullptr;
    QMenu *move_menu = nullptr;
    QHash<QString, AppletMeta> catalog; // by applet name
};

// The list of panels. Owned by its settings_page.
class PanelListPage : public QObject
{
    Q_OBJECT
public:
    explicit PanelListPage(settings_page *page);

private:
    void load();
    void add_panel();
    void confirm_remove(int row);
    void remove_panel(const QString &id);

    settings_page *page;
    ListWidget *list = nullptr;
    AppletDelegate *delegate = nullptr;
    QPushButton *add_button = nullptr;
};

class PanelSettings : public QObject, panel_page_interface
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID FOREST_PANEL_PAGE_IID FILE "panelsettings.json")
    Q_INTERFACES(panel_page_interface)

public:
    settings_page *create_page(const panel_page_context &context) override;
};

#endif // PANELSETTINGS_H
