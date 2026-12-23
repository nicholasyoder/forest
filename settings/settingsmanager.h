// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SETTINGSMANAGER_H
#define SETTINGSMANAGER_H

#include <QFrame>
#include <QHash>
#include <QLineEdit>
#include <QPointer>
#include <QStackedLayout>
#include <QStandardItemModel>
#include <QTreeView>
#include <functional>

#include "panelpages.h"
#include "settings_plugin_interface.h"

class SearchFilterModel;

class SettingsManager : public QFrame
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.forest.Settings")

public:
    SettingsManager();
    ~SettingsManager();

    void set_initial_path(QString path){ initial_path = path; }
    void show_window();

public slots:
    void load_settings_ui();
    void open_path(QString path);
    // Called by later launches; an empty path keeps the current page.
    Q_SCRIPTABLE void OpenPage(const QString &path, const QString &activation_token);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private slots:
    void open_index(QModelIndex index);
    void collapse_others(const QModelIndex &index);
    void update_widgets(QUuid parent_id, QList<settings_item*> items);
    void search_changed(const QString &text);
    // Matches the pages of panels and their applets to Panel.conf.
    void sync_panel_pages();

private:
    void load_plugins();
    void build_tree();
    void add_page(settings_page *page);
    QStandardItem *add_item(settings_page *page);
    void sort_pages(QStandardItem *parent);
    settings_page *create_panel_page(const panelpages::Page &info);
    void remove_panel_page(const QString &id);
    void set_search_text(QStandardItem *item, settings_page *page);
    void open_page(settings_page *page);
    void highlight_match(const QModelIndex &page_index);
    QModelIndex first_match();
    void display_widgets(QUuid parent_id, QList<settings_item*> items);
    QWidget* create_group(QUuid page_id, settings_widget_group *group);
    QWidget* create_control(QUuid page_id, settings_widget* item, std::function<void()> visibility_changed = {});

    QTreeView *tree = nullptr;
    QStandardItemModel *model = nullptr;
    SearchFilterModel *proxy = nullptr;
    QLineEdit *search_field = nullptr;
    QStackedLayout *stacked_layout = nullptr;

    QList<settings_page*> pages; // from settings plugins, in no order
    QHash<QString, panelpages::Module> panel_modules;
    QHash<QString, settings_page*> panel_pages; // by panelpages::Page::id()
    QHash<QUuid, settings_page*> page_hash;
    QHash<QString, QStandardItem*> path_items; // category IDs and page paths
    QHash<QUuid, QWidget*> stack_hash; // pages; layout indices shift when one is replaced
    QHash<QUuid, QList<QPair<QString, QPointer<QWidget>>>> row_frames; // page ID -> (search text, ControlWidget or titled WidgetGroup)
    QPersistentModelIndex shown_index; // source index of the open page
    QString initial_path;
    QSize normal_size;
    bool start_maximized = false;
    bool loaded = false;
    QPersistentModelIndex hovered_index;
};
#endif // SETTINGSMANAGER_H
