// SPDX-License-Identifier: LGPL-3.0-or-later

#include "settingsmanager.h"
#include "pluginloader.h"
#include "settingsrow.h"
#include "xdgactivation.h"

#include <QCloseEvent>
#include <QDebug>
#include <QDir>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QIconEngine>
#include <QPainter>
#include <QHBoxLayout>
#include <QLabel>
#include <QKeyEvent>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSortFilterProxyModel>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>

namespace {

// Fusion tints selected icons with the highlight color; the QSS border marks selection.
class UntintedIconEngine : public QIconEngine {
public:
    UntintedIconEngine(const QIcon &icon) : icon(icon) {}
    void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override {
        icon.paint(painter, rect, Qt::AlignCenter, untinted(mode), state);
    }
    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
        return icon.pixmap(size, untinted(mode), state);
    }
    QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State state, qreal scale) override {
        return icon.pixmap(size, scale, untinted(mode), state);
    }
    QSize actualSize(const QSize &size, QIcon::Mode mode, QIcon::State state) override {
        return icon.actualSize(size, untinted(mode), state);
    }
    QIconEngine *clone() const override { return new UntintedIconEngine(icon); }
private:
    static QIcon::Mode untinted(QIcon::Mode mode){ return mode == QIcon::Selected ? QIcon::Normal : mode; }
    QIcon icon;
};

class UntintedIconDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
protected:
    void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override {
        QStyledItemDelegate::initStyleOption(option, index);
        if (!option->icon.isNull())
            option->icon = QIcon(new UntintedIconEngine(option->icon));
    }
};

// indexAt() also matches the indent area left of nested rows; only the item cell counts.
QModelIndex item_at(const QTreeView *tree, const QPoint &pos){
    QModelIndex index = tree->indexAt(pos);
    return index.isValid() && tree->visualRect(index).contains(pos) ? index : QModelIndex();
}

// Paints only the item cell: with a styled ::item background, QTreeView also fills the
// indent area left of nested rows (background only, no border).
class CategoryTreeView : public QTreeView {
public:
    using QTreeView::QTreeView;
protected:
    void drawRow(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        QStyleOptionViewItem opt = option;
        opt.rect = visualRect(index);
        opt.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver | QStyle::State_HasFocus);
        if (selectionModel()->isSelected(index)) opt.state |= QStyle::State_Selected;
        if (item_at(this, viewport()->mapFromGlobal(QCursor::pos())) == index) opt.state |= QStyle::State_MouseOver;
        if (hasFocus() && currentIndex() == index) opt.state |= QStyle::State_HasFocus;
        opt.viewItemPosition = QStyleOptionViewItem::OnlyOne;
        itemDelegateForIndex(index)->paint(painter, opt, index);
    }
};

const QString plugin_dir = QString(FOREST_LIB_DIR) + "/settings";
const int PageIdRole = Qt::UserRole;
const int SearchTextRole = Qt::UserRole + 1; // title, category, keywords, row labels
const int BaseSearchTextRole = Qt::UserRole + 2; // without row labels

QStringList query_words(const QString &query){
    return query.toLower().split(' ', Qt::SkipEmptyParts);
}

QStringList row_labels(const QList<settings_item*> &items){
    QStringList labels;
    foreach (settings_item *item, items) {
        if (!item->name().isEmpty()) labels += item->name();
        if (!item->description().isEmpty()) labels += item->description();
        if (settings_category *group = dynamic_cast<settings_category*>(item))
            labels += row_labels(group->child_items());
    }
    return labels;
}

// Mirrors the control's show/hide onto its row and its enabled state onto the row's labels.
// The row is never disabled: under a disabled parent, the control's setEnabled(true) is a silent no-op.
class RowSync : public QObject {
public:
    RowSync(QWidget *control, QWidget *row, QList<QWidget*> labels, std::function<void()> visibility_changed)
        : QObject(row), control(control), row(row), labels(labels), visibility_changed(visibility_changed)
    {
        if (control->testAttribute(Qt::WA_WState_ExplicitShowHide) && control->testAttribute(Qt::WA_WState_Hidden))
            row->hide();
        sync_enabled();
        control->installEventFilter(this);
    }
protected:
    bool eventFilter(QObject *, QEvent *event) override {
        if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent) {
            bool shown = event->type() == QEvent::ShowToParent;
            if (row->isHidden() == shown) {
                row->setVisible(shown);
                if (visibility_changed) visibility_changed();
            }
        }
        else if (event->type() == QEvent::EnabledChange) {
            sync_enabled();
        }
        return false;
    }
private:
    void sync_enabled(){
        foreach (QWidget *label, labels) label->setEnabled(control->isEnabled());
    }
    QWidget *control, *row;
    QList<QWidget*> labels;
    std::function<void()> visibility_changed;
};

}

// Keeps rows whose search text contains every query word; ancestors of matches stay via recursive filtering.
class SearchFilterModel : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;
    void set_query(const QString &query){
        beginFilterChange();
        words = query_words(query);
        endFilterChange(QSortFilterProxyModel::Direction::Rows);
    }
protected:
    bool filterAcceptsRow(int row, const QModelIndex &parent) const override {
        const QModelIndex idx = sourceModel()->index(row, 0, parent);
        if (words.isEmpty()) return true;
        QString text = idx.data(SearchTextRole).toString();
        if (text.isEmpty()) return false;
        foreach (const QString &word, words)
            if (!text.contains(word)) return false;
        return true;
    }
private:
    QStringList words;
};

SettingsManager::SettingsManager(){
    this->setWindowTitle("Forest Settings");
    this->setWindowIcon(QIcon::fromTheme("preferences-system"));

    setObjectName("settingsWindow");

    stacked_layout = new QStackedLayout;
    stacked_layout->setContentsMargins(QMargins(0,0,0,0));

    QHBoxLayout *hlayout = new QHBoxLayout(this);
    hlayout->setContentsMargins(QMargins(0,0,0,0));
    hlayout->setSpacing(0);

    model = new QStandardItemModel(this);
    proxy = new SearchFilterModel(this);
    proxy->setSourceModel(model);
    proxy->setRecursiveFilteringEnabled(true);

    // Spacing goes on a wrapper: QLineEdit places its clear button ignoring its own QSS margin.
    QFrame *search_box = new QFrame;
    search_box->setObjectName("settingsSearchBox");
    QVBoxLayout *search_layout = new QVBoxLayout(search_box);
    search_layout->setContentsMargins(QMargins(0,0,0,0));
    search_field = new QLineEdit;
    search_layout->addWidget(search_field);
    search_field->setObjectName("settingsSearchField");
    search_field->setPlaceholderText("Search");
    search_field->setClearButtonEnabled(true);
    search_field->installEventFilter(this);
    connect(search_field, &QLineEdit::textChanged, this, &SettingsManager::search_changed);
    QShortcut *find_shortcut = new QShortcut(QKeySequence::Find, this);
    connect(find_shortcut, &QShortcut::activated, this, [this]{
        search_field->setFocus();
        search_field->selectAll();
    });

    tree = new CategoryTreeView;
    tree->setObjectName("settingsCategoryTree");
    tree->setModel(proxy);
    tree->setHeaderHidden(true);
    tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tree->setExpandsOnDoubleClick(false);
    tree->setItemDelegate(new UntintedIconDelegate(tree));
    tree->viewport()->installEventFilter(this);
    connect(tree, &QTreeView::clicked, this, &SettingsManager::open_index);
    connect(tree, &QTreeView::activated, this, &SettingsManager::open_index);
    connect(tree, &QTreeView::expanded, this, &SettingsManager::collapse_others);

    QFrame *sidebar = new QFrame;
    sidebar->setObjectName("settingsSidebar");
    QVBoxLayout *sidebar_layout = new QVBoxLayout(sidebar);
    sidebar_layout->setContentsMargins(QMargins(0,0,0,0));
    sidebar_layout->setSpacing(0);
    sidebar_layout->addWidget(search_box);
    sidebar_layout->addWidget(tree, 1);

    hlayout->addWidget(sidebar);
    hlayout->addLayout(stacked_layout, 1);

    QSettings settings("Forest", "Settings");
    normal_size = settings.value("window/size", QSize(1000, 720)).toSize().expandedTo(QSize(600, 450));
    start_maximized = settings.value("window/maximized", false).toBool();
    resize(normal_size);
    XdgActivation::instance(); // binds asynchronously; must be ready by the first OpenPage
}

SettingsManager::~SettingsManager(){}

void SettingsManager::show_window(){
    // Load before showing so the initial page is laid out at the real window size on first paint.
    if (!loaded)
        load_settings_ui();
    if (start_maximized)
        showMaximized();
    else
        show();
}

void SettingsManager::resizeEvent(QResizeEvent *event){
    QFrame::resizeEvent(event);
    if (!isMaximized() && !isFullScreen())
        normal_size = event->size();
}

void SettingsManager::closeEvent(QCloseEvent *event){
    QSettings settings("Forest", "Settings");
    settings.setValue("window/size", normal_size);
    settings.setValue("window/maximized", isMaximized());
    QFrame::closeEvent(event);
}

bool SettingsManager::eventFilter(QObject *watched, QEvent *event){
    if (watched == search_field && event->type() == QEvent::KeyPress) {
        int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Escape && !search_field->text().isEmpty()) {
            search_field->clear();
            return true;
        }
        if (key == Qt::Key_Down) {
            tree->setFocus();
            return true;
        }
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            open_index(tree->currentIndex());
            return true;
        }
    }
    // At fractional scales the hover border bleeds past the row's update rect and leaves lines behind.
    if (watched == tree->viewport() && (event->type() == QEvent::HoverMove || event->type() == QEvent::HoverLeave)) {
        QModelIndex index = event->type() == QEvent::HoverMove
            ? item_at(tree, static_cast<QHoverEvent*>(event)->position().toPoint()) : QModelIndex();
        if (index != hovered_index) {
            hovered_index = index;
            tree->viewport()->update();
        }
    }
    if (watched == tree->viewport()
        && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease
            || event->type() == QEvent::MouseButtonDblClick)) {
        QPoint pos = static_cast<QMouseEvent*>(event)->position().toPoint();
        if (tree->indexAt(pos).isValid() && !item_at(tree, pos).isValid())
            return true; // indent area of a nested row
    }
    return QFrame::eventFilter(watched, event);
}

void SettingsManager::load_settings_ui(){
    load_plugins();
    build_tree();
    loaded = true;
    open_path(initial_path);
}

void SettingsManager::OpenPage(const QString &path, const QString &activation_token){
    if (!path.isEmpty()) {
        if (!loaded) {
            initial_path = path;
        } else {
            search_field->clear();
            sync_panel_pages(); // Panel.conf may have been edited by hand
            const QModelIndex before = shown_index;
            open_path(path);
            if (shown_index == before) {
                if (settings_page *page = page_hash.value(shown_index.data(PageIdRole).toUuid()))
                    if (panel_pages.values().contains(page))
                        page->notify_opened();
            }
        }
    }
    if (isMinimized())
        setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    XdgActivation::instance()->activateWindow(this, activation_token);
}

void SettingsManager::load_plugins(){
    QDir dir(plugin_dir);
    for (const QString &file : dir.entryList({"*.so"}, QDir::Files, QDir::Name)) {
        QString err;
        QJsonObject metadata;
        settings_plugin_interface *plugin = pluginloader::load<settings_plugin_interface>(
            dir.filePath(file), QLatin1String(FOREST_SETTINGS_PLUGIN_IID), &err, &metadata);
        if (!plugin && pluginloader::readMetadata(dir.filePath(file), QLatin1String(FOREST_PANEL_PAGE_IID)))
            continue; // loaded by create_panel_page()
        if (!plugin) {
            qWarning() << "Not a settings plugin:" << file << err;
            continue;
        }
        const QList<settings_page_info> infos = settingspages::fromMetadata(metadata);
        foreach (settings_page *page, plugin->pages()) {
            if (!page) continue;
            const auto info = std::find_if(infos.cbegin(), infos.cend(),
                [page](const settings_page_info &i){ return i.path == page->path(); });
            if (info != infos.cend())
                page->set_info(*info);
            else
                qWarning() << "No metadata for settings page" << page->path() << "in" << file;
            pages.append(page);
            add_page(page);
        }
    }
    panel_modules = panelpages::scanModules(plugin_dir);
}

void SettingsManager::add_page(settings_page *page){
    page_hash[page->id()] = page;
    connect(page, &settings_page::open_requested, this, [this](QString path){
        search_field->clear(); // a filtered-out target has no proxy index
        open_path(path);
    });
    connect(page, &settings_page::panels_changed, this, &SettingsManager::sync_panel_pages);
}

// Appends the page's item under its parent page or category; sort_pages() puts it in place.
QStandardItem *SettingsManager::add_item(settings_page *page){
    QString path = page->path();
    QString cat_id = path.section('/', 0, 0);
    QString parent_path = path.section('/', 0, -2);
    QStandardItem *parent = nullptr;
    if (path.count('/') == 0 || !path_items.contains(cat_id)) {
        qWarning() << "Unknown settings category:" << path;
        parent = path_items["other"];
    }
    else {
        parent = path_items.value(parent_path);
        if (!parent) {
            qWarning() << "Missing parent page for" << path;
            parent = path_items[cat_id];
        }
    }

    QStandardItem *item = new QStandardItem(QIcon::fromTheme(page->icon()), page->name());
    item->setData(page->id(), PageIdRole);
    parent->appendRow(item);
    path_items[path] = item;
    return item;
}

// By (order, title). Moves only what's out of place: a moved row loses its expanded state.
void SettingsManager::sort_pages(QStandardItem *parent){
    QList<QPair<settings_page*, QStandardItem*>> sorted;
    for (int row = 0; row < parent->rowCount(); row++)
        sorted.append({page_hash.value(parent->child(row)->data(PageIdRole).toUuid()), parent->child(row)});
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b){
        if (a.first->order() != b.first->order()) return a.first->order() < b.first->order();
        return a.first->name().localeAwareCompare(b.first->name()) < 0;
    });
    for (int row = 0; row < sorted.size(); row++) {
        QStandardItem *item = sorted[row].second;
        if (item->row() != row)
            parent->insertRow(row, parent->takeRow(item->row()));
    }
}

void SettingsManager::build_tree(){
    foreach (const settings_category_info &cat, settingspages::categories()) {
        QStandardItem *item = new QStandardItem(QIcon::fromTheme(cat.icon), cat.title);
        model->appendRow(item);
        path_items[cat.id] = item;
    }

    // Parents before children.
    std::stable_sort(pages.begin(), pages.end(), [](settings_page *a, settings_page *b){
        return a->path().count('/') < b->path().count('/');
    });
    QSet<QStandardItem*> parents;
    foreach (settings_page *page, pages) {
        if (path_items.contains(page->path())) {
            qWarning() << "Duplicate settings page path:" << page->path();
            continue;
        }
        parents.insert(add_item(page)->parent());
    }
    foreach (QStandardItem *parent, parents)
        sort_pages(parent);
    sync_panel_pages();

    // Hide empty categories; a single page with no subpages becomes the category itself
    // (not a panel, which can gain some).
    for (int row = model->rowCount() - 1; row >= 0; row--) {
        QStandardItem *cat = model->item(row);
        if (!cat->hasChildren()) {
            path_items.remove(path_items.key(cat));
            model->removeRow(row);
        }
        else if (cat->rowCount() == 1 && !cat->child(0)->hasChildren()
                 && !panel_pages.values().contains(page_hash.value(cat->child(0)->data(PageIdRole).toUuid()))) {
            QStandardItem *only = cat->child(0);
            cat->setData(only->data(PageIdRole), PageIdRole);
            path_items[path_items.key(only)] = cat;
            cat->removeRow(0);
        }
    }

    foreach (settings_page *page, pages) {
        QStandardItem *item = path_items.value(page->path());
        if (item && item->data(PageIdRole).toUuid() == page->id())
            set_search_text(item, page);
    }
}

settings_page *SettingsManager::create_panel_page(const panelpages::Page &info){
    QString err;
    auto *plugin = pluginloader::load<panel_page_interface>(info.file, QLatin1String(FOREST_PANEL_PAGE_IID), &err);
    settings_page *page = plugin ? plugin->create_page(info.context) : nullptr;
    if (!page) {
        qWarning() << "No settings page for" << info.id() << "from" << info.file << err;
        return nullptr;
    }
    panel_pages[info.id()] = page;
    add_page(page);
    return page;
}

void SettingsManager::remove_panel_page(const QString &id){
    settings_page *page = panel_pages.take(id);
    page_hash.remove(page->id());
    row_frames.remove(page->id());
    if (QStandardItem *item = path_items.take(page->path()))
        item->parent()->removeRow(item->row());
    delete stack_hash.take(page->id());
    delete page; // and its binder, dropping pending edits
}

void SettingsManager::sync_panel_pages(){
    QSettings settings("Forest", "Panel");
    const QList<panelpages::Page> wanted = panelpages::pages(panelconfig::readPanels(settings), panel_modules);

    settings_page *shown = page_hash.value(shown_index.data(PageIdRole).toUuid());
    const bool shown_is_current = shown && proxy->mapToSource(tree->currentIndex()) == shown_index;
    const QString shown_path = shown ? shown->path() : QString();

    QSet<QString> ids;
    foreach (const panelpages::Page &info, wanted) ids.insert(info.id());
    // Applets before panels, whose items own theirs.
    QStringList removed;
    foreach (const QString &id, panel_pages.keys()) {
        if (ids.contains(id)) continue;
        if (panel_pages[id]->path().count('/') > 1) removed.prepend(id);
        else removed.append(id);
    }

    // Applets that moved to another panel leave their old one before it goes.
    foreach (const panelpages::Page &info, wanted) {
        settings_page *page = panel_pages.value(info.id());
        if (!page || page->path() == info.info.path) continue;
        if (QStandardItem *item = path_items.take(page->path()))
            item->parent()->removeRow(item->row());
        page->set_path(info.info.path);
    }
    foreach (const QString &id, removed) {
        if (panel_pages[id] == shown) shown = nullptr;
        remove_panel_page(id);
    }

    QSet<QStandardItem*> parents;
    foreach (const panelpages::Page &info, wanted) {
        settings_page *page = panel_pages.value(info.id());
        if (!page) page = create_panel_page(info);
        if (!page) continue;
        page->set_info(info.info);
        QStandardItem *item = path_items.value(info.info.path);
        if (!item) item = add_item(page);
        else {
            item->setText(page->name());
            item->setIcon(QIcon::fromTheme(page->icon()));
            item->setData(page->id(), PageIdRole); // the list of panels is the category itself
        }
        set_search_text(item, page);
        if (item->parent()) parents.insert(item->parent());
    }
    foreach (QStandardItem *parent, parents)
        sort_pages(parent);

    // Moving a row invalidates its indexes.
    if (shown) {
        shown_index = path_items[shown->path()]->index();
        if (shown_is_current) {
            const QModelIndex index = proxy->mapFromSource(shown_index);
            tree->setCurrentIndex(index);
            if (proxy->hasChildren(index)) tree->expand(index);
        }
    }
    else if (!shown_path.isEmpty()) {
        search_field->clear();
        // An applet's panel, or the list of panels if that's gone too.
        const QString path = shown_path.section('/', 0, -2);
        open_path(path_items.contains(path) ? path : panelpages::root);
    }
}

void SettingsManager::set_search_text(QStandardItem *item, settings_page *page){
    QStandardItem *cat = item;
    while (cat->parent()) cat = cat->parent();
    QStringList base = QStringList{page->name(), cat->text()} + page->keywords();
    // Rows built on open (Hotkeys, Autostart, Displays) are only found through title and keywords.
    QStringList full = base + row_labels(page->child_items());
    item->setData(base.join('\n').toLower(), BaseSearchTextRole);
    item->setData(full.join('\n').toLower(), SearchTextRole);
}

void SettingsManager::open_path(QString path){
    while (path.endsWith('/')) path.chop(1);
    QStandardItem *item = path_items.value(path);
    if (!item && !path.isEmpty())
        qWarning() << "Unknown settings page:" << path;
    if (!item)
        item = model->item(0);
    if (!item) return;
    open_index(proxy->mapFromSource(item->index()));
}

void SettingsManager::search_changed(const QString &text){
    proxy->set_query(text);
    if (!text.trimmed().isEmpty()) {
        tree->expandAll();
        QModelIndex match = first_match();
        if (match.isValid())
            tree->setCurrentIndex(match);
        else
            tree->selectionModel()->clear();
        return;
    }
    tree->collapseAll();
    QModelIndex shown = proxy->mapFromSource(shown_index);
    open_index(shown.isValid() ? shown : proxy->index(0, 0));
}

QModelIndex SettingsManager::first_match(){
    QModelIndex index = proxy->index(0, 0);
    while (index.isValid() && !index.data(PageIdRole).isValid())
        index = proxy->index(0, 0, index);
    return index;
}

// Arrow keys only move the current row; click and Enter open it.
void SettingsManager::open_index(QModelIndex index){
    if (!index.isValid()) return;
    while (!index.data(PageIdRole).isValid() && proxy->hasChildren(index))
        index = proxy->index(0, 0, index);
    tree->setCurrentIndex(index);

    bool searching = !search_field->text().trimmed().isEmpty();
    if (!searching) {
        QModelIndex top = index;
        while (top.parent().isValid()) top = top.parent();
        collapse_others(top);
        for (QModelIndex p = index.parent(); p.isValid(); p = p.parent())
            tree->expand(p);
        if (proxy->hasChildren(index))
            tree->expand(index);
    }

    settings_page *page = page_hash.value(index.data(PageIdRole).toUuid());
    if (!page) return;
    QModelIndex source = proxy->mapToSource(index);
    if (source != shown_index) {
        shown_index = source;
        open_page(page);
    }
    if (searching)
        highlight_match(index);
}

void SettingsManager::collapse_others(const QModelIndex &index){
    if (index.parent().isValid() || !search_field->text().trimmed().isEmpty()) return;
    for (int row = 0; row < proxy->rowCount(); row++)
        if (row != index.row())
            tree->collapse(proxy->index(row, 0));
}

void SettingsManager::highlight_match(const QModelIndex &page_index){
    // Only when the query needs a row label to match, i.e. title, category and keywords don't cover it.
    QString base = page_index.data(BaseSearchTextRole).toString();
    QStringList words;
    foreach (const QString &word, query_words(search_field->text()))
        if (!base.contains(word)) words += word;
    if (words.isEmpty()) return;

    QPointer<QWidget> best;
    int best_score = 0;
    for (const auto &row : row_frames.value(page_index.data(PageIdRole).toUuid())) {
        int score = 0;
        foreach (const QString &word, words)
            if (row.first.contains(word)) score++;
        if (score > best_score && row.second) {
            best = row.second;
            best_score = score;
        }
    }
    QPointer<QScrollArea> area = qobject_cast<QScrollArea*>(stacked_layout->currentWidget());
    if (!best || !area) return;

    // After the new page's layout has run, or ensureWidgetVisible sees stale geometry.
    QTimer::singleShot(0, best, [best, area]{
        if (area) area->ensureWidgetVisible(best, 0, 50);
        settingsrow::flash(best, "searchmatch", true, 1500);
    });
}

void SettingsManager::open_page(settings_page *page){
    page->notify_opened();
    if (page->child_items().isEmpty()) return;
    // Once only: a second run would rebuild from widgets the first one's page owns.
    connect(page, &settings_category::updated, this, &SettingsManager::update_widgets, Qt::UniqueConnection);
    display_widgets(page->id(), page->child_items());
}

void SettingsManager::update_widgets(QUuid parent_id, QList<settings_item*> items){
    row_frames.remove(parent_id);
    QWidget *old = stack_hash.take(parent_id);
    // Rebuilding a background page mustn't steal the view.
    QPointer<QWidget> keep = stacked_layout->currentWidget() == old ? nullptr : stacked_layout->currentWidget();
    delete old;
    display_widgets(parent_id, items);
    if (keep) stacked_layout->setCurrentWidget(keep);
}

void SettingsManager::display_widgets(QUuid parent_id, QList<settings_item*> items){
    if(stack_hash.contains(parent_id)){
        stacked_layout->setCurrentWidget(stack_hash[parent_id]);
        return;
    }

    // Capped by QSS max-width so groups, titles, and rows stay aligned when the window widens.
    QFrame *column = new QFrame;
    column->setObjectName("settingsControlsColumn");
    QVBoxLayout *page_layout = new QVBoxLayout(column);
    foreach(settings_item* item, items){
        if (settings_widget *widget_item = dynamic_cast<settings_widget*>(item)) {
            page_layout->addWidget(widget_item->is_custom() ? widget_item->widget() : create_control(parent_id, widget_item));
            continue;
        }
        if (settings_widget_group *widget_group = dynamic_cast<settings_widget_group*>(item))
            page_layout->addWidget(create_group(parent_id, widget_group));
    }
    page_layout->addStretch(1);

    QFrame *controls_pane = new QFrame;
    controls_pane->setObjectName("settingsControlsPane");
    QHBoxLayout *pane_layout = new QHBoxLayout(controls_pane);
    pane_layout->setContentsMargins(QMargins(0,0,0,0));
    pane_layout->setSpacing(0);
    pane_layout->addStretch(0);
    pane_layout->addWidget(column, 1);
    pane_layout->addStretch(0);

    QScrollArea *controls_area = new QScrollArea;
    controls_area->setObjectName("settingsScrollArea");
    if (stacked_layout->geometry().isValid())
        controls_area->resize(stacked_layout->geometry().size());
    controls_area->setWidget(controls_pane);
    controls_area->setWidgetResizable(true);
    controls_area->setFocusPolicy(Qt::NoFocus);

    stacked_layout->addWidget(controls_area);
    stack_hash[parent_id] = controls_area;
    stacked_layout->setCurrentWidget(controls_area);
}

QWidget* SettingsManager::create_group(QUuid page_id, settings_widget_group *group){
    QWidget *column = new QWidget;
    QVBoxLayout *column_layout = new QVBoxLayout(column);
    column_layout->setContentsMargins(QMargins(0,0,0,0));
    column_layout->setSpacing(0);

    QFrame *frame = new QFrame;
    frame->setObjectName("settingsGroup");
    if (!group->name().isEmpty()) {
        QLabel *title = new QLabel(group->name());
        title->setObjectName("settingsGroupTitle");
        column_layout->addWidget(title);
        row_frames[page_id].append({group->name().toLower(), frame});
    }
    column_layout->addWidget(frame);

    QVBoxLayout *group_layout = new QVBoxLayout(frame);
    group_layout->setContentsMargins(QMargins(0,0,0,0));
    group_layout->setSpacing(0);
    // ControlWidget rows (children of frame, so the lambda can't outlive them); each holds groupposition.
    auto rows = std::make_shared<QList<QWidget*>>();
    // Positions skip hidden rows; a group with none visible hides with its title.
    auto update_positions = [column, rows]{
        QList<QWidget*> visible;
        foreach (QWidget *row, *rows)
            if (!row->isHidden()) visible.append(row);
        column->setVisible(!visible.isEmpty() || rows->isEmpty());
        for (int i = 0; i < visible.size(); i++) {
            QString position = visible.size() == 1 ? "only" : i == 0 ? "first" : i == visible.size() - 1 ? "last" : "middle";
            QWidget *control = visible[i];
            if (control->property("groupposition").toString() == position) continue;
            control->setProperty("groupposition", position);
            settingsrow::repolish(control);
        }
    };
    foreach (settings_item *sub_item, group->child_items()) {
        settings_widget *sub_widget = dynamic_cast<settings_widget*>(sub_item);
        if (!sub_widget) continue;
        if (sub_widget->is_custom()) {
            group_layout->addWidget(sub_widget->widget());
            continue;
        }
        QWidget *row = create_control(page_id, sub_widget, update_positions);
        group_layout->addWidget(row);
        rows->append(row);
    }

    update_positions();
    return column;
}

QWidget* SettingsManager::create_control(QUuid page_id, settings_widget* item, std::function<void()> visibility_changed){
    QFrame *control_widget = new QFrame;
    control_widget->setObjectName("settingsRow");
    QHBoxLayout *h_layout = new QHBoxLayout(control_widget);
    h_layout->setContentsMargins(QMargins(0,0,0,0));
    h_layout->setSpacing(0);
    QList<QWidget*> labels;
    if (!item->name().isEmpty()) {
        QVBoxLayout *label_layout = new QVBoxLayout;
        label_layout->setContentsMargins(QMargins(0,0,0,0));
        label_layout->setSpacing(0);
        QLabel *name_label = new QLabel(item->name());
        label_layout->addWidget(name_label);
        labels.append(name_label);
        QLabel *description_label = new QLabel(item->description());
        description_label->setObjectName("settingsRowDescription");
        description_label->setWordWrap(true);
        description_label->setHidden(item->description().isEmpty());
        connect(item, &settings_item::description_changed, description_label, [description_label](const QString &text) {
            description_label->setText(text);
            description_label->setHidden(text.isEmpty());
        });
        label_layout->addWidget(description_label);
        labels.append(description_label);
        h_layout->addLayout(label_layout, 1);
        row_frames[page_id].append({(item->name() + '\n' + item->description()).toLower(), control_widget});
    }
    // Unnamed rows are full width.
    h_layout->addWidget(item->widget(), item->name().isEmpty() ? 1 : 0);

    // After reparenting: setParent hides a visible widget, which would read as the page hiding it.
    new RowSync(item->widget(), control_widget, labels, visibility_changed);
    return control_widget;
}
