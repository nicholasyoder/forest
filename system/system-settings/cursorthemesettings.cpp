// SPDX-License-Identifier: LGPL-3.0-or-later

#include "cursorthemesettings.h"
#include "xcursorparse.h"

#include "forestbus.h"
#include "sessionenv.h"
#include "../../library/fstyleloader/toolkitsync.h"

#include <QDir>
#include <QFile>
#include <QLabel>
#include <QPainter>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>

#include <X11/Xcursor/Xcursor.h>

class NominalSizeSpinBox : public QSpinBox
{
public:
    explicit NominalSizeSpinBox(QWidget *parent = nullptr) : QSpinBox(parent)
    {
        setRange(xcursor::kMinFallbackSize, xcursor::kMaxFallbackSize);
    }

    void setAllowedSizes(const QList<int> &sizes)
    {
        m_sizes = sizes;
        if (m_sizes.isEmpty())
            setRange(xcursor::kMinFallbackSize, xcursor::kMaxFallbackSize);
        else
            setRange(m_sizes.first(), m_sizes.last());
    }

    void stepBy(int steps) override
    {
        if (m_sizes.isEmpty()) {
            QSpinBox::stepBy(steps);
            return;
        }
        setValue(xcursor::stepSize(value(), steps, m_sizes));
    }

protected:
    StepEnabled stepEnabled() const override
    {
        if (m_sizes.isEmpty())
            return QSpinBox::stepEnabled();
        StepEnabled flags = StepNone;
        if (value() < m_sizes.last())
            flags |= StepUpEnabled;
        if (value() > m_sizes.first())
            flags |= StepDownEnabled;
        return flags;
    }

    QValidator::State validate(QString &input, int &pos) const override
    {
        const QValidator::State base = QSpinBox::validate(input, pos);
        if (m_sizes.isEmpty() || base == QValidator::Invalid)
            return base;
        // Mark off-grid numbers Intermediate so Enter/focus-out triggers fixup() snapping.
        if (base == QValidator::Acceptable && !m_sizes.contains(valueFromText(input)))
            return QValidator::Intermediate;
        return base;
    }

    void fixup(QString &input) const override
    {
        if (m_sizes.isEmpty()) {
            QSpinBox::fixup(input);
            return;
        }
        QString stripped = input;
        if (!prefix().isEmpty() && stripped.startsWith(prefix()))
            stripped.remove(0, prefix().size());
        if (!suffix().isEmpty() && stripped.endsWith(suffix()))
            stripped.chop(suffix().size());
        stripped = stripped.trimmed();

        bool ok = false;
        const int parsed = locale().toInt(stripped, &ok);
        const int target = ok ? parsed : value();
        const int snapped = xcursor::snapSize(target, m_sizes);
        input = prefix() + textFromValue(snapped) + suffix();
    }

private:
    QList<int> m_sizes;
};

namespace {

const QString cursor_preview_names[] = {
    QStringLiteral("left_ptr"),
    QStringLiteral("left_ptr_watch"),
    QStringLiteral("wait"),
    QStringLiteral("hand2"),
    QStringLiteral("text"),
    QStringLiteral("size_all"),
    QStringLiteral("size_fdiag"),
    QStringLiteral("cross"),
};

} // namespace

CursorThemeSettings::CursorThemeSettings(){
    settings_item = new settings_page("appearance/cursor", "Cursor", "preferences-desktop-mouse", 20);
    settings_item->set_keywords({"mouse", "pointer", "size"});
    connect(settings_item, &settings_category::opened, this, &CursorThemeSettings::load_cursor_themes);

    QLabel *note_label = new QLabel(tr(
        "Changes apply immediately to new applications; some already-open apps may need to be reopened."));
    note_label->setObjectName("settingsNoteLabel");
    note_label->setWordWrap(true);
    settings_item->add_child(new settings_widget("", "", note_label));

    size_input = new NominalSizeSpinBox;
    size_input->setSuffix(tr(" px"));
    size_input->setKeyboardTracking(false); // one write per edit, not per keystroke
    connect(size_input, &QSpinBox::valueChanged, this, &CursorThemeSettings::set_cursor_size);
    settings_widget *size_item = new settings_widget("Size", "", size_input);
    settings_item->add_child(size_item);

    cursor_theme_list = new ListWidget();
    cursor_theme_list->setMinimumHeight(5);
    cursor_theme_list->setExclusiveCheck(true);
    cursor_theme_list->setSelectionMode(QAbstractItemView::NoSelection);
    int cursor_preview_size = 22;
    int cursor_count = sizeof(cursor_preview_names) / sizeof(cursor_preview_names[0]);
    cursor_theme_list->setItemDelegate(new WideIconDelegate(cursor_theme_list, QSize(cursor_count*cursor_preview_size, cursor_preview_size)));
    settings_widget *cursor_theme_list_item = new settings_widget("","", cursor_theme_list);
    settings_item->add_child(cursor_theme_list_item);

    connect(cursor_theme_list, &ListWidget::itemExclusivlySelected, this, &CursorThemeSettings::set_cursor_theme);
}

void CursorThemeSettings::load_cursor_themes(){
    QStringList theme_list;

    // Icon-theme roots: legacy ~/.icons plus <datadir>/icons for each XDG data dir.
    theme_search_dirs = {QDir::home().filePath(QStringLiteral(".icons"))};
    for (const QString &path : QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))
        theme_search_dirs.append(QDir(path).filePath(QStringLiteral("icons")));
    theme_search_dirs.removeDuplicates();

    for (const QString &dir_path : std::as_const(theme_search_dirs)) {
        QDir dir(dir_path);
        const QStringList themes = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &theme : themes) {
            if (theme == QLatin1String("default"))
                continue;
            const QString cursors_path = dir.filePath(theme + QStringLiteral("/cursors"));
            if (QDir(cursors_path).exists() && !theme_list.contains(theme))
                theme_list.append(theme);
        }
    }

    theme_list.sort();
    // Loading must not write index.theme back.
    const QSignalBlocker blocker(size_input);
    cursor_theme_list->clear();
    theme_nominal_sizes.clear();

    const sessionenv::CursorConfig saved = sessionenv::readCursorConfig(sessionenv::defaultCursorIndexPath());
    QString current_theme = saved.theme;
    if (current_theme.isEmpty())
        current_theme = qEnvironmentVariable("XCURSOR_THEME").trimmed();

    int current_size = saved.size;
    if (current_size <= 0) {
        bool ok = false;
        const int env_size = qEnvironmentVariable("XCURSOR_SIZE").toInt(&ok);
        current_size = (ok && env_size > 0) ? env_size : xcursor::kDefaultCursorSize;
    }

    for (const QString &theme : std::as_const(theme_list)) {
        theme_nominal_sizes.insert(theme, xcursor::themeNominalSizes(theme, theme_search_dirs));
        auto *item = new QListWidgetItem(theme);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(current_theme == theme ? Qt::Checked : Qt::Unchecked);
        QList<QPixmap> pixmaps;
        for (const QString &cursor : cursor_preview_names)
            pixmaps.append(get_cursor_preview(theme, cursor));
        item->setIcon(QIcon(combine_pixmaps(pixmaps)));
        cursor_theme_list->addItem(item);
    }

    apply_sizes_for_theme(current_theme, current_size);
}

void CursorThemeSettings::apply_sizes_for_theme(const QString &theme, int requested_size)
{
    QList<int> sizes = theme_nominal_sizes.value(theme);
    if (sizes.isEmpty() && !theme.isEmpty() && !theme_search_dirs.isEmpty()) {
        sizes = xcursor::themeNominalSizes(theme, theme_search_dirs);
        if (!sizes.isEmpty())
            theme_nominal_sizes.insert(theme, sizes);
    }

    size_input->setAllowedSizes(sizes);
    const int target = requested_size > 0 ? requested_size : xcursor::kDefaultCursorSize;
    size_input->setValue(xcursor::snapSize(target, sizes));

    if (sizes.isEmpty()) {
        size_input->setToolTip(QString());
    } else {
        QStringList labels;
        labels.reserve(sizes.size());
        for (int s : std::as_const(sizes))
            labels.append(QString::number(s));
        size_input->setToolTip(tr("Available sizes: %1 px").arg(labels.join(QStringLiteral(", "))));
    }
}

QPixmap CursorThemeSettings::get_cursor_preview(QString theme, QString cursor, int size){
    QByteArray theme_name = QFile::encodeName(theme);
    QByteArray cursor_name = QFile::encodeName(cursor);
    XcursorImage *xc_image = XcursorLibraryLoadImage(cursor_name.constData(), theme_name.constData(), size);
    if (!xc_image) {
        return QPixmap();
    }
    QImage qImage((uchar *)xc_image->pixels, xc_image->width, xc_image->height, QImage::Format_ARGB32);
    QPixmap pixmap = QPixmap::fromImage(qImage);
    XcursorImageDestroy(xc_image);
    return pixmap;
}

QPixmap CursorThemeSettings::combine_pixmaps(QList<QPixmap> pixmaps){
    if (pixmaps.isEmpty())
        return QPixmap();

    int padding = 20;
    int new_width = 0;
    int new_height = 0;

    for (const QPixmap &pixmap : pixmaps) {
        new_width += pixmap.width();
        new_height = qMax(new_height, pixmap.height());
    }
    new_width += padding*2;

    QPixmap result(new_width, new_height);
    result.fill(Qt::transparent);

    QPainter painter(&result);
    int x = padding;
    for (const QPixmap &pixmap : pixmaps) {
        painter.drawPixmap(x, 0, pixmap);
        x += pixmap.width();
    }

    return result;
}

void CursorThemeSettings::set_cursor_size(){
    QListWidgetItem* current_theme_item = nullptr;
    for (int i = 0; i < cursor_theme_list->count(); ++i) {
        QListWidgetItem* item = cursor_theme_list->item(i);
        if (item->checkState() == Qt::Checked) {
            current_theme_item = item;
            break;
        }
    }
    if (current_theme_item)
        set_cursor_theme(current_theme_item);
}

void CursorThemeSettings::set_cursor_theme(QListWidgetItem *item){
    const QString theme = item->text();
    {
        const QSignalBlocker blocker(size_input);
        apply_sizes_for_theme(theme, size_input->value());
    }
    const int size = size_input->value();

    // Atomic save triggers Biome's index.theme watcher; GTK/portal follow via GSettings/ini.
    sessionenv::writeCursorConfig(sessionenv::defaultCursorIndexPath(), theme, size);
    toolkitsync::applyCursorTheme(theme, size);

    // Update this process, the session's activation env (when owned), and forest's launchers.
    sessionenv::applyCursorEnvToProcess(theme, size);
    sessionenv::pushCursorActivationEnvironment(theme, size);
    forestbus::callAsync(forestbus::shell, QStringLiteral("reloadCursorEnvironment"));
}
