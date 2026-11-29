// SPDX-License-Identifier: LGPL-3.0-or-later

#include "notifypopup.h"

#include <cstring>

#include <QDBusArgument>
#include <QDialog>
#include <QFileInfo>
#include <QImage>
#include <QMouseEvent>
#include <QScrollArea>
#include <QStyle>
#include <QUrl>
#include <QWindow>

#include <LayerShellQt/Window>
#include <qt6xdg/XdgDesktopFile>

#include "miscutills.h"
#include "../../notificationsconfig.h"

namespace {
constexpr int icon_size = 32;
constexpr int image_size = 48;

// Spec body-markup -> safe Qt rich text: only b/i/u/a(http, https, mailto)/br survive, everything else is escaped or dropped.
QString sanitize_markup(const QString &body){
    static const QRegularExpression tag("<(/?)(b|i|u|a|br|img)\\b([^>]*?)(/?)>", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression href("\\bhref\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)')");
    auto text = [](QString t) {
        t.replace("&lt;", "<").replace("&gt;", ">").replace("&quot;", "\"").replace("&apos;", "'").replace("&amp;", "&");
        return t.toHtmlEscaped().replace('\n', "<br>");
    };
    QString out;
    int pos = 0;
    auto it = tag.globalMatch(body);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += text(body.mid(pos, m.capturedStart() - pos));
        pos = m.capturedEnd();
        const QString name = m.captured(2).toLower();
        const bool closing = !m.captured(1).isEmpty();
        if (name == "img") continue;
        if (name == "br") { out += "<br>"; continue; }
        if (name == "a" && !closing) {
            const QRegularExpressionMatch h = href.match(m.captured(3));
            QString url = h.hasMatch() ? (h.captured(1).isEmpty() ? h.captured(2) : h.captured(1)) : QString();
            url.replace("&amp;", "&");
            const QString scheme = QUrl(url).scheme().toLower();
            if (scheme == "http" || scheme == "https" || scheme == "mailto") {
                out += "<a href=\"" + url.toHtmlEscaped() + "\">";
                continue;
            }
            out += "<a>"; // keeps </a> balanced
            continue;
        }
        out += closing ? "</" + name + ">" : "<" + name + ">";
    }
    return out + text(body.mid(pos));
}

notifypopup::Urgency parse_urgency(const QVariantMap &hints){
    const auto it = hints.constFind(QStringLiteral("urgency"));
    if (it == hints.constEnd())
        return notifypopup::Urgency::Normal;
    bool ok = false;
    const uint val = it->toUInt(&ok);
    if (!ok)
        return notifypopup::Urgency::Normal;
    if (val == 0) return notifypopup::Urgency::Low;
    if (val == 2) return notifypopup::Urgency::Critical;
    return notifypopup::Urgency::Normal;
}

QString urgency_property(notifypopup::Urgency u){
    switch (u) {
    case notifypopup::Urgency::Low: return QStringLiteral("low");
    case notifypopup::Urgency::Critical: return QStringLiteral("critical");
    case notifypopup::Urgency::Normal: return QStringLiteral("normal");
    }
    return QStringLiteral("normal");
}

// Decode freedesktop image-data / image_data / icon_data struct (iiibiiay).
QImage decode_image_data(const QVariant &v){
    if (!v.isValid() || v.userType() != qMetaTypeId<QDBusArgument>())
        return {};
    const QDBusArgument arg = v.value<QDBusArgument>();
    if (arg.currentType() != QDBusArgument::StructureType
        || arg.currentSignature() != QLatin1String("(iiibiiay)"))
        return {};

    int width = 0, height = 0, rowstride = 0, bits_per_sample = 0, channels = 0;
    bool has_alpha = false;
    QByteArray data;
    arg.beginStructure();
    arg >> width >> height >> rowstride >> has_alpha >> bits_per_sample >> channels >> data;
    arg.endStructure();

    constexpr int max_dim = 4096;
    if (width <= 0 || height <= 0 || width > max_dim || height > max_dim || bits_per_sample != 8)
        return {};

    QImage::Format fmt = QImage::Format_Invalid;
    if (has_alpha && channels == 4) fmt = QImage::Format_RGBA8888;
    else if (!has_alpha && channels == 3) fmt = QImage::Format_RGB888;
    else if (!has_alpha && channels == 4) fmt = QImage::Format_RGBX8888;
    else return {};

    // GdkPixbuf may omit trailing rowstride padding on the last row.
    const qint64 line_bytes = qint64(width) * channels;
    if (rowstride < line_bytes || data.size() < qint64(height - 1) * rowstride + line_bytes)
        return {};

    QImage img(width, height, fmt);
    if (img.isNull())
        return {};
    for (int y = 0; y < height; ++y)
        std::memcpy(img.scanLine(y), data.constData() + qint64(y) * rowstride, size_t(line_bytes));
    return img;
}

QPixmap pixmap_from_image(const QImage &img, int max_logical, qreal dpr){
    if (img.isNull())
        return {};
    const int logical = qBound(icon_size, qMax(img.width(), img.height()), max_logical);
    const int target = qRound(logical * dpr);
    QPixmap pm = QPixmap::fromImage(img.scaled(target, target, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    pm.setDevicePixelRatio(dpr);
    return pm;
}

QPixmap load_icon_or_image(const QString &spec, qreal dpr, int file_max_px, int theme_px){
    if (spec.isEmpty())
        return {};
    QString path;
    if (spec.startsWith(QLatin1String("file://")))
        path = QUrl(spec).toLocalFile();
    else if (spec.startsWith(QLatin1Char('/')))
        path = spec;

    if (!path.isEmpty()) {
        const QFileInfo fi(path);
        if (!fi.exists() || !fi.isFile())
            return {};
        if (path.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive)
            || path.endsWith(QLatin1String(".svgz"), Qt::CaseInsensitive)) {
            const QIcon icon(path);
            return icon.isNull() ? QPixmap() : icon.pixmap(QSize(file_max_px, file_max_px), dpr);
        }
        return pixmap_from_image(QImage(path), file_max_px, dpr);
    }

    const QIcon icon = XdgIcon::fromTheme(spec);
    return icon.isNull() ? QPixmap() : icon.pixmap(QSize(theme_px, theme_px), dpr);
}

bool load_desktop_entry(const QString &raw, XdgDesktopFile &out){
    QString entry = raw.trimmed();
    if (entry.isEmpty() || entry.contains('/') || entry.contains('\\') || entry.contains(QLatin1String("..")))
        return false;
    if (entry.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive))
        entry.chop(8);
    if (entry.isEmpty())
        return false;
    if (out.load(entry + QLatin1String(".desktop")))
        return true;
    const QString lower = entry.toLower();
    return lower != entry && out.load(lower + QLatin1String(".desktop"));
}

QStringList category_icon_names(const QString &category){
    const QString cat = category.trimmed().toLower();
    if (cat.isEmpty())
        return {};
    if (cat.endsWith(QLatin1String(".error")))
        return {QStringLiteral("dialog-error")};
    if (cat == QLatin1String("email.bounced"))
        return {QStringLiteral("mail-mark-junk"), QStringLiteral("dialog-warning"), QStringLiteral("mail-unread")};
    if (cat == QLatin1String("network.disconnected"))
        return {QStringLiteral("network-offline"), QStringLiteral("network-error")};
    if (cat == QLatin1String("presence.offline"))
        return {QStringLiteral("user-offline")};

    const QString group = cat.section('.', 0, 0);
    if (group == QLatin1String("email"))
        return {QStringLiteral("mail-unread"), QStringLiteral("mail-message-new")};
    if (group == QLatin1String("im"))
        return {QStringLiteral("mail-message-new"), QStringLiteral("im-user")};
    if (group == QLatin1String("network"))
        return {QStringLiteral("network-wired"), QStringLiteral("network-transmit-receive")};
    if (group == QLatin1String("device"))
        return {QStringLiteral("drive-removable-media"), QStringLiteral("media-removable")};
    if (group == QLatin1String("presence"))
        return {QStringLiteral("user-online"), QStringLiteral("user-available")};
    if (group == QLatin1String("transfer"))
        return {QStringLiteral("document-save"), QStringLiteral("folder-download")};
    return {};
}
}

notifypopup::notifypopup(const QString &app_name, const QString &summary, const QString &body, const QString &app_icon,
                         const QStringList &actions, const QVariantMap &hints, int timeout, uint id){
    setWindowFlags(Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);
    setAutoFillBackground(true);

    QVBoxLayout *contentsvlayout = new QVBoxLayout;
    contentsvlayout->setContentsMargins(QMargins(0,0,0,0));
    contentsvlayout->setSpacing(0);

    QHBoxLayout *tophlayout = new QHBoxLayout;
    tophlayout->setContentsMargins(QMargins(0,0,0,0));
    tophlayout->setSpacing(0);

    iconlabel = new QLabel;
    iconlabel->setObjectName("notifyIcon");
    tophlayout->addWidget(iconlabel, 0, Qt::AlignTop);

    QVBoxLayout *topvlayout = new QVBoxLayout;
    topvlayout->setContentsMargins(QMargins(0,0,0,0));
    topvlayout->setSpacing(0);

    summarylabel = new QLabel;
    summarylabel->setTextFormat(Qt::PlainText); // body-markup isn't advertised for summary
    summarylabel->setObjectName("notifySummary");
    topvlayout->addWidget(summarylabel);

    appnamelabel = new QLabel;
    appnamelabel->setTextFormat(Qt::PlainText);
    appnamelabel->setObjectName("notifyAppName");
    topvlayout->addWidget(appnamelabel);
    topvlayout->addStretch(1);

    tophlayout->addLayout(topvlayout);
    tophlayout->addStretch(1);

    QPushButton *closebt = new QPushButton;
    closebt->setIcon(QIcon::fromTheme("dialog-close"));
    closebt->setObjectName("notifyCloseButton");
    connect(closebt, &QPushButton::clicked, this, [this]{ closepopup(2); }); // spec reason: dismissed
    tophlayout->addWidget(closebt, 0, Qt::AlignTop);
    contentsvlayout->addLayout(tophlayout);

    bodylabel = new FadingLabel(QString());
    bodylabel->setTextFormat(Qt::RichText);
    bodylabel->setOpenExternalLinks(true);
    bodylabel->setObjectName("notifyBody");
    bodylabel->setWordWrap(true);
    bodylabel->setAlignment(Qt::AlignTop);
    contentsvlayout->addWidget(bodylabel);

    actionsbox = new QFrame;
    actionsbox->setObjectName("notifyActions");
    actionslayout = new QHBoxLayout(actionsbox);
    actionslayout->setContentsMargins(QMargins(0,0,0,0));
    contentsvlayout->addWidget(actionsbox);

    QVBoxLayout *basevlayout = new QVBoxLayout;
    basevlayout->setContentsMargins(QMargins(0,0,0,0));
    basevlayout->setSpacing(0);

    QFrame *contents_box = new QFrame;
    contents_box->setObjectName("notifyContents");
    contents_box->setLayout(contentsvlayout);
    basevlayout->addWidget(contents_box);

    timeout_bar = new NonSegmentedProgressBar;
    basevlayout->addWidget(timeout_bar);

    QVBoxLayout *vlayout = new QVBoxLayout(this);
    vlayout->setContentsMargins(QMargins(0,0,0,0));
    popup_frame = new QFrame;
    popup_frame->setObjectName("notifyPopup");
    popup_frame->setLayout(basevlayout);
    vlayout->addWidget(popup_frame);

    QSettings settings("Forest", "Forest");
    settings.beginGroup(notificationsconfig::group);
    min_timeout = settings.value(notificationsconfig::min_timeout, notificationsconfig::min_timeout_default).toInt() * 1000;
    max_timeout = qMax(min_timeout, settings.value(notificationsconfig::max_timeout, notificationsconfig::max_timeout_default).toInt() * 1000);
    default_timeout = settings.value(notificationsconfig::default_timeout, notificationsconfig::default_timeout_default).toInt() * 1000;
    qreal height_percent = settings.value(notificationsconfig::height, notificationsconfig::height_default).toReal();
    qreal width_percent = settings.value(notificationsconfig::width, notificationsconfig::width_default).toReal();

    QScreen *screen = ScreenTracker::primary();
    if (!screen)
        screen = qApp->primaryScreen();
    QRect screengeo = screen->availableGeometry();
    popup_frame->setMaximumSize(screengeo.width() * width_percent, screengeo.height() * height_percent);

    winId(); // force native window creation so windowHandle() is valid
    windowHandle()->setScreen(screen);
    const QString position = settings.value(notificationsconfig::position, notificationsconfig::position_default).toString();
    anchor_top = position.startsWith("top");
    anchor_left = position.endsWith("left");
    layer_window = LayerShellQt::Window::get(windowHandle());
    layer_window->setLayer(LayerShellQt::Window::LayerOverlay);
    layer_window->setAnchors(LayerShellQt::Window::Anchors(
        (anchor_top ? LayerShellQt::Window::AnchorTop : LayerShellQt::Window::AnchorBottom)
        | (anchor_left ? LayerShellQt::Window::AnchorLeft : LayerShellQt::Window::AnchorRight)));
    layer_window->setKeyboardInteractivity(LayerShellQt::Window::KeyboardInteractivityNone);
    layer_window->setScope("forest-notification");

    popupid = id;

    timeout_anim = new QVariantAnimation(this);
    timeout_anim->setStartValue(1.0);
    timeout_anim->setEndValue(0.0);
    connect(timeout_anim, &QVariantAnimation::valueChanged, this, [this](const QVariant &v){ timeout_bar->setValue(v.toReal()); });
    connect(timeout_anim, &QVariantAnimation::finished, this, [this]{
        if (timeout_anim->currentTime() >= timeout_anim->duration()) closepopup(1); // not a stop(); spec reason: expired
    });

    apply_content(app_name, summary, body, app_icon, actions, hints, timeout);
    overlap = read_stack_overlap();
}

void notifypopup::apply_content(const QString &app_name, const QString &summary, const QString &body, const QString &app_icon,
                                const QStringList &actions, const QVariantMap &hints, int timeout){
    resident_ = hints.value(QStringLiteral("resident")).toBool();
    transient_ = hints.value(QStringLiteral("transient")).toBool();
    urgency_ = parse_urgency(hints);

    const QString category = hints.value(QStringLiteral("category")).toString().trimmed();
    const QString desktop_entry = hints.value(QStringLiteral("desktop-entry")).toString().trimmed();
    XdgDesktopFile desktop;
    const bool has_desktop = load_desktop_entry(desktop_entry, desktop);

    QString display_app_name = app_name;
    if (has_desktop) {
        const QString desktop_name = desktop.name();
        if (!desktop_name.isEmpty()) {
            QString entry_id = desktop_entry;
            if (entry_id.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive))
                entry_id.chop(8);
            if (display_app_name.isEmpty()
                || (display_app_name.contains('.') && display_app_name.compare(entry_id, Qt::CaseInsensitive) == 0))
                display_app_name = desktop_name;
        }
    }

    summary_text = summary;
    body_html = sanitize_markup(body);
    summarylabel->setText(summary);
    appnamelabel->setText(display_app_name);
    appnamelabel->setVisible(!display_app_name.isEmpty());
    bodylabel->setText(body_html);
    iconlabel->setPixmap(resolve_icon(app_icon, app_name, hints, has_desktop ? &desktop : nullptr, category));
    set_actions(actions);
    apply_style_properties(urgency_property(urgency_), category);
    apply_timeout(timeout);
}

void notifypopup::apply_style_properties(const QString &urgency_name, const QString &category){
    const bool changed = popup_frame->property("urgency").toString() != urgency_name
        || popup_frame->property("category").toString() != category;
    popup_frame->setProperty("urgency", urgency_name);
    popup_frame->setProperty("category", category);
    if (!changed)
        return;
    popup_frame->style()->unpolish(popup_frame);
    popup_frame->style()->polish(popup_frame);
    for (QWidget *child : popup_frame->findChildren<QWidget*>()) {
        child->style()->unpolish(child);
        child->style()->polish(child);
    }
}

void notifypopup::set_actions(const QStringList &actions){
    // Drop the old buttons, keeping the leading stretch spacer out of the way.
    while (QLayoutItem *item = actionslayout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    actionslayout->addStretch(1);
    has_default_action = false;
    // actions is a flat [key, label, key, label, ...] list; "default" is a click on the popup itself.
    for (int i = 0; i + 1 < actions.size(); i += 2) {
        const QString key = actions[i];
        if (key == "default") {
            has_default_action = true;
            continue;
        }
        QPushButton *actionbt = new QPushButton(actions[i + 1]);
        actionbt->setObjectName("notifyActionButton");
        connect(actionbt, &QPushButton::clicked, this, [this, key]{ emit actionInvoked(popupid, key); });
        actionslayout->addWidget(actionbt);
    }
    actionsbox->setVisible(actionslayout->count() > 1);
}

// timeout is the spec's expire_timeout: -1 server default, 0 never, else clamped to [min, max].
// Critical notifications never auto-expire; transient ones always do (unless critical).
void notifypopup::apply_timeout(int timeout){
    if (urgency_ == Urgency::Critical) {
        full_timeout = 0;
    } else if (timeout < 0) {
        full_timeout = default_timeout;
    } else if (timeout == 0) {
        full_timeout = transient_ ? default_timeout : 0;
    } else {
        full_timeout = qBound(min_timeout, timeout, max_timeout);
    }
    if (transient_ && urgency_ != Urgency::Critical && full_timeout == 0)
        full_timeout = min_timeout > 0 ? min_timeout : notificationsconfig::default_timeout_default * 1000;

    timeout_anim->stop();
    timeout_bar->setVisible(full_timeout > 0);
    if (full_timeout > 0) {
        timeout_bar->setValue(1);
        timeout_anim->setDuration(full_timeout);
        if (started && !underMouse())
            timeout_anim->start();
    }
}

void notifypopup::update_content(const QString &app_name, const QString &summary, const QString &body, const QString &app_icon,
                                 const QStringList &actions, const QVariantMap &hints, int timeout){
    apply_content(app_name, summary, body, app_icon, actions, hints, timeout);
    if (underMouse() && full_timeout > 0) { // the pointer hold applies to the new timeout too
        timeout_anim->start();
        timeout_anim->pause();
    }
}

void notifypopup::set_stack_offset(int offset){
    QMargins margins;
    (anchor_top ? margins.setTop(offset) : margins.setBottom(offset));
    layer_window->setMargins(margins);
}

int notifypopup::read_stack_overlap() const{
    // Last matching rule wins; handles "margin: a [b [c [d]]]" and margin-top/bottom.
    const QString side = anchor_top ? "bottom" : "top";
    int overlap = 0;
    QRegularExpression rule("(?:^|[},])\\s*#notifyPopup\\b(?:\\s*,[^{}]*)?\\s*\\{([^}]*)\\}");
    QRegularExpressionMatchIterator it = rule.globalMatch(qApp->styleSheet());
    while (it.hasNext()) {
        for (const QString &decl : it.next().captured(1).split(';')) {
            const QString key = decl.section(':', 0, 0).trimmed();
            QStringList v = decl.section(':', 1).simplified().split(' ', Qt::SkipEmptyParts);
            if (v.isEmpty()) continue;
            if (key == "margin") { // top is the 1st value; bottom the 3rd, else the 1st/2nd
                const int i = (side == "bottom" && v.size() > 2) ? 2 : 0;
                overlap = v.value(i).remove("px").toInt();
            } else if (key == "margin-" + side) {
                overlap = v.first().remove("px").toInt();
            }
        }
    }
    return overlap;
}

// Timers start when mapped: popups can be held back during startup.
void notifypopup::showEvent(QShowEvent *){
    if (started) return;
    started = true;
    if (full_timeout > 0)
        timeout_anim->start();
}

void notifypopup::resizeEvent(QResizeEvent *){
    emit heightChanged();
}

// Spec precedence: image-data -> image-path -> app_icon -> icon_data -> desktop-entry -> app_name -> category -> fallback.
QPixmap notifypopup::resolve_icon(const QString &app_icon, const QString &app_name, const QVariantMap &hints,
                                  const XdgDesktopFile *desktop, const QString &category) const{
    const qreal dpr = windowHandle() ? windowHandle()->devicePixelRatio() : devicePixelRatioF();

    QImage img = decode_image_data(hints.value(QStringLiteral("image-data")));
    if (img.isNull())
        img = decode_image_data(hints.value(QStringLiteral("image_data")));
    if (!img.isNull())
        return pixmap_from_image(img, image_size, dpr);

    QString image_path = hints.value(QStringLiteral("image-path")).toString();
    if (image_path.isEmpty())
        image_path = hints.value(QStringLiteral("image_path")).toString();
    if (QPixmap pm = load_icon_or_image(image_path, dpr, image_size, icon_size); !pm.isNull())
        return pm;

    if (QPixmap pm = load_icon_or_image(app_icon, dpr, icon_size, icon_size); !pm.isNull())
        return pm;

    if (QImage icon_img = decode_image_data(hints.value(QStringLiteral("icon_data"))); !icon_img.isNull())
        return pixmap_from_image(icon_img, image_size, dpr);

    if (desktop) {
        if (QPixmap pm = load_icon_or_image(desktop->iconName(), dpr, icon_size, icon_size); !pm.isNull())
            return pm;
    }

    if (!app_name.isEmpty()) {
        if (QIcon icon = XdgIcon::fromTheme(app_name); !icon.isNull())
            return icon.pixmap(QSize(icon_size, icon_size), dpr);
        const QString lower = app_name.toLower();
        if (lower != app_name) {
            if (QIcon icon = XdgIcon::fromTheme(lower); !icon.isNull())
                return icon.pixmap(QSize(icon_size, icon_size), dpr);
        }
        if (!desktop) {
            XdgDesktopFile by_name;
            if (load_desktop_entry(app_name, by_name)) {
                if (QPixmap pm = load_icon_or_image(by_name.iconName(), dpr, icon_size, icon_size); !pm.isNull())
                    return pm;
            }
        }
    }

    if (!category.isEmpty()) {
        const QStringList names = category_icon_names(category);
        if (!names.isEmpty()) {
            if (QIcon icon = XdgIcon::fromTheme(names); !icon.isNull())
                return icon.pixmap(QSize(icon_size, icon_size), dpr);
        }
    }

    const QStringList fallback = (urgency_ == Urgency::Critical)
        ? QStringList{QStringLiteral("dialog-error"), QStringLiteral("dialog-warning"), QStringLiteral("dialog-information"), QStringLiteral("unknown")}
        : QStringList{QStringLiteral("dialog-information"), QStringLiteral("unknown")};
    return XdgIcon::fromTheme(fallback).pixmap(QSize(icon_size, icon_size), dpr);
}

void notifypopup::enterEvent(QEnterEvent *){
    if (timeout_anim->state() == QAbstractAnimation::Running)
        timeout_anim->pause();
    if (has_default_action || bodylabel->is_clipped())
        setCursor(Qt::PointingHandCursor);
}

void notifypopup::leaveEvent(QEvent *){
    if (timeout_anim->state() == QAbstractAnimation::Paused)
        timeout_anim->resume();
    unsetCursor();
}

/* Open a scrollable detail window if the body text was clipped in the popup */
void notifypopup::mouseReleaseEvent(QMouseEvent *event){
    if (event->button() != Qt::LeftButton) return;
    if (has_default_action) {
        emit actionInvoked(popupid, "default");
        return;
    }
    if (!bodylabel->is_clipped()) return;

    QDialog *detail = new QDialog;
    detail->setAttribute(Qt::WA_DeleteOnClose);
    detail->setWindowTitle(summary_text);
    detail->setObjectName("notifyDetail");

    QLabel *header = new QLabel("<b>" + summary_text.toHtmlEscaped() + "</b>");
    header->setWordWrap(true);

    QLabel *body_label = new QLabel(body_html);
    body_label->setTextFormat(Qt::RichText);
    body_label->setOpenExternalLinks(true);
    body_label->setWordWrap(true);
    body_label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::LinksAccessibleByMouse);
    body_label->setAlignment(Qt::AlignTop);

    QWidget *scroll_contents = new QWidget;
    scroll_contents->setObjectName("notifyDetailContent");

    QVBoxLayout *scroll_layout = new QVBoxLayout(scroll_contents);
    scroll_layout->addWidget(body_label);
    scroll_layout->addStretch(1);

    QScrollArea *scroll = new QScrollArea;
    scroll->setObjectName("notifyDetailScroll");
    scroll->setWidget(scroll_contents);
    scroll->setWidgetResizable(true);

    QVBoxLayout *layout = new QVBoxLayout(detail);
    layout->addWidget(header);
    layout->addSpacing(4);
    layout->addWidget(scroll);
    QSize screensize = detail->screen()->availableSize();
    detail->resize(qreal(screensize.width()) * 0.5, qreal(screensize.height()) * 0.75);
    detail->show();
    detail->raise();
    detail->activateWindow();
}
