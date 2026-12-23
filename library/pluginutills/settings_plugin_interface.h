// SPDX-License-Identifier: LGPL-3.0-or-later

#ifndef SETTINGS_PLUGIN_INTERFACE_H
#define SETTINGS_PLUGIN_INTERFACE_H

#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QUuid>
#include <QWidget>

#include "settingspageinfo.h"

// Base settings item class with name and optional description
class settings_item : public QObject {
    Q_OBJECT
public:
    explicit settings_item(const QString &name, const QString &description = QString())
        : item_name(name), item_description(description), item_id(QUuid::createUuid()) {}
    void set_name(const QString &name) { item_name = name; }
    void set_description(const QString &description) {
        if (description == item_description)
            return;
        item_description = description;
        emit description_changed(description);
    }
    const QString &name() const { return item_name; }
    const QString &description() const { return item_description; }
    const QUuid &id() const { return item_id; }
signals:
    void description_changed(const QString &description);
private:
    QString item_name;
    QString item_description;
    QUuid item_id;
};

// Settings category with icon and child settings items
class settings_category : public settings_item {
    Q_OBJECT
public:
    explicit settings_category(const QString &name, const QString &description = QString(),
                               const QString &icon = QString())
        : settings_item(name, description), item_icon(icon) {}
    ~settings_category() override { clear(); }
    void set_icon(const QString &icon) { item_icon = icon; }
    void add_child(settings_item *child) { item_children.append(child); }
    void clear() {
        qDeleteAll(item_children);
        item_children.clear();
    }
    const QString &icon() const { return item_icon; }
    const QList<settings_item *> &child_items() const { return item_children; }
signals:
    void opened();
    void updated(const QUuid &id, const QList<settings_item *> &new_child_items);
public slots:
    void notify_opened() { emit opened(); }
    void notify_updated() { emit updated(id(), child_items()); }
private:
    QString item_icon;
    QList<settings_item *> item_children;
};

// Group of widgets; the optional title is shown above it and searched.
class settings_widget_group : public settings_category {
    Q_OBJECT
public:
    explicit settings_widget_group(const QString &title = QString()) : settings_category(title) {}
};

// Settings row: name on the left (description below it), widget on the right; unnamed rows are full width.
// The row follows the widget's setVisible / setEnabled. Custom widgets are placed as-is.
class settings_widget : public settings_item {
    Q_OBJECT
public:
    explicit settings_widget(const QString &name, const QString &description = QString(),
                             QWidget *widget = nullptr, bool custom = false)
        : settings_item(name, description) {
        set_widget(widget);
        set_custom(custom);
    }
    ~settings_widget() override {
        if (staging_parent)
            staging_parent->deleteLater();
        if (item_widget)
            item_widget->deleteLater();
    }
    QWidget *widget() const { return item_widget.data(); }
    bool is_custom() const { return custom_widget; }
    void set_widget(QWidget *widget) {
        item_widget = widget;
        // Keep unattached controls in a hidden parent until SettingsManager reparents them,
        // so setVisible(true) before first open doesn't pop them up as top-level windows.
        if (widget && !widget->parentWidget()) {
            if (!staging_parent)
                staging_parent = new QWidget;
            widget->setParent(staging_parent);
        }
    }
    void set_custom(bool custom) { custom_widget = custom; }
private:
    QPointer<QWidget> item_widget; // the row frame may already have deleted it
    QPointer<QWidget> staging_parent;
    bool custom_widget = false;
};

// Page in the settings tree. Its title, icon, order and keywords come from the plugin's
// JSON metadata (settings_page_info), matched by path.
class settings_page : public settings_category {
    Q_OBJECT
public:
    explicit settings_page(const QString &path) : settings_category(path), page_path(path) {}
    void set_info(const settings_page_info &info) {
        set_name(info.name);
        set_icon(info.icon);
        page_order = info.order;
        page_keywords = info.keywords;
    }
    const QString &path() const { return page_path; }
    void set_path(const QString &path) { page_path = path; }
    int order() const { return page_order; }
    const QStringList &keywords() const { return page_keywords; }
signals:
    // Asks the settings app to show another page.
    void open_requested(const QString &path);
    // Panel.conf's panels or applets changed, so their pages need updating.
    void panels_changed();
private:
    QString page_path;
    int page_order = 0;
    QStringList page_keywords;
};

class settings_plugin_interface {
public:
    virtual ~settings_plugin_interface() = default;
    virtual QList<settings_page *> pages() = 0;
};

// A panel, or an applet on it, to make a settings page for. Neither for the list of panels.
struct panel_page_context {
    QString path;
    QString panel_id; // empty for the list of panels
    QString applet_id; // empty for the panel's own page
};

// Pages that exist once per panel or applet instance. Metadata: panelpages::Module.
// Everything the page needs must be parented to it: pages come and go with their instance.
class panel_page_interface {
public:
    virtual ~panel_page_interface() = default;
    virtual settings_page *create_page(const panel_page_context &context) = 0;
};

#define FOREST_SETTINGS_PLUGIN_IID "forest.settings.plugin.interface/4"
#define FOREST_PANEL_PAGE_IID "forest.settings.panel.page/1"

QT_BEGIN_NAMESPACE
Q_DECLARE_INTERFACE(settings_plugin_interface, FOREST_SETTINGS_PLUGIN_IID)
Q_DECLARE_INTERFACE(panel_page_interface, FOREST_PANEL_PAGE_IID)
QT_END_NAMESPACE

#endif // SETTINGS_PLUGIN_INTERFACE_H
