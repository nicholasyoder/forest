// SPDX-License-Identifier: LGPL-3.0-or-later

#include "sharepicker.h"

#include "extforeigntoplevelhandle.h"
#include "extforeigntoplevellist.h"
#include "screengrab.h"
#include "toplevelcapture.h"

#include <QDialogButtonBox>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QIcon>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTextLayout>
#include <QTimer>
#include <QVBoxLayout>

namespace {

constexpr QSize kThumbSize(224, 140);
constexpr QSize kCardSize(244, 196);
constexpr int kCardInset = 4;
constexpr int kCardRadius = 8;
constexpr int kThumbPadding = 6;
constexpr int kPreviewRole = Qt::UserRole + 1;

QPixmap renderThumbnail(const QImage &shot, const QIcon &fallback, const QPalette &pal, qreal dpr) {
    QPixmap pm(kThumbSize * dpr);
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    const QRectF rect(0.0, 0.0, kThumbSize.width(), kThumbSize.height());
    QPainterPath clip;
    clip.addRoundedRect(rect, kCardRadius - 2, kCardRadius - 2);

    QColor bg = pal.color(QPalette::Base);
    bg = bg.lightness() < 128 ? bg.darker(120) : bg.darker(106);
    p.fillPath(clip, bg);
    p.setClipPath(clip);

    if (!shot.isNull()) {
        const QSize targetPx = (rect.size() * dpr).toSize();
        QImage scaled = shot.scaled(targetPx, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        scaled.setDevicePixelRatio(dpr);
        const QSizeF logicalSize = QSizeF(scaled.size()) / dpr;
        const QPointF topLeft((rect.width() - logicalSize.width()) / 2.0,
                              (rect.height() - logicalSize.height()) / 2.0);
        p.drawImage(topLeft, scaled);
    } else if (!fallback.isNull()) {
        const int iconSize = 48;
        const QRect iconRect((kThumbSize.width() - iconSize) / 2,
                             (kThumbSize.height() - iconSize) / 2,
                             iconSize, iconSize);
        fallback.paint(&p, iconRect);
    }
    return pm;
}

// Paints a card with an accent border on selection instead of Qt's highlight wash over the preview.
class CardDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override {
        return kCardSize;
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override {
        p->save();
        p->setRenderHint(QPainter::Antialiasing);

        const bool selected = opt.state & QStyle::State_Selected;
        const bool hovered = opt.state & QStyle::State_MouseOver;
        const QPalette &pal = opt.palette;

        const QRectF card = QRectF(opt.rect).adjusted(kCardInset, kCardInset, -kCardInset, -kCardInset);
        QPainterPath frame;
        frame.addRoundedRect(card, kCardRadius, kCardRadius);

        QColor fill = pal.color(QPalette::Base);
        if (hovered && !selected)
            fill = fill.lightness() < 128 ? fill.lighter(115) : fill.darker(103);
        p->fillPath(frame, fill);

        const QRectF thumbRect(card.left() + kThumbPadding, card.top() + kThumbPadding,
                               card.width() - 2 * kThumbPadding, kThumbSize.height());
        const QPixmap pm = index.data(kPreviewRole).value<QPixmap>();
        if (!pm.isNull()) {
            const QSizeF pmSize = QSizeF(pm.size()) / pm.devicePixelRatio();
            const QPointF topLeft(thumbRect.x() + (thumbRect.width() - pmSize.width()) / 2.0,
                                  thumbRect.y() + (thumbRect.height() - pmSize.height()) / 2.0);
            p->drawPixmap(topLeft, pm);
        }

        QFont font = opt.font;
        if (selected)
            font.setBold(true);
        p->setFont(font);
        p->setPen(pal.color(QPalette::Text));

        const QRectF textRect(card.left() + kThumbPadding, thumbRect.bottom() + 4,
                              card.width() - 2 * kThumbPadding,
                              card.bottom() - thumbRect.bottom() - 8);
        drawElidedLines(p, textRect, index.data(Qt::DisplayRole).toString(), font);

        if (selected) {
            p->setPen(QPen(pal.color(QPalette::Highlight), 2.0));
            p->drawPath(frame);
        } else {
            QColor border = pal.color(QPalette::Mid);
            border.setAlpha(hovered ? 180 : 100);
            p->setPen(QPen(border, 1.0));
            p->drawPath(frame);
        }

        p->restore();
    }

private:
    static void drawElidedLines(QPainter *p, const QRectF &rect, const QString &text, const QFont &font) {
        const QFontMetrics fm(font);
        const int lineHeight = fm.lineSpacing();
        const int maxLines = qMax(1, int(rect.height()) / qMax(1, lineHeight));
        const QStringList paragraphs = text.split(QLatin1Char('\n'));

        QStringList lines;
        for (int pi = 0; pi < paragraphs.size() && lines.size() < maxLines; ++pi) {
            QTextLayout layout(paragraphs[pi], font);
            layout.beginLayout();
            while (lines.size() < maxLines) {
                QTextLine line = layout.createLine();
                if (!line.isValid())
                    break;
                line.setLineWidth(rect.width());
                const bool lastSlot = (lines.size() == maxLines - 1);
                const int start = line.textStart();
                const bool moreText = (start + line.textLength() < paragraphs[pi].size())
                    || (pi + 1 < paragraphs.size());
                if (lastSlot && moreText) {
                    lines.append(fm.elidedText(paragraphs[pi].mid(start), Qt::ElideRight, int(rect.width())));
                } else {
                    lines.append(paragraphs[pi].mid(start, line.textLength()));
                }
            }
            layout.endLayout();
        }

        qreal y = rect.top() + qMax(0.0, (rect.height() - lines.size() * lineHeight) / 2.0);
        for (const QString &l : lines) {
            p->drawText(QRectF(rect.left(), y, rect.width(), lineHeight),
                        Qt::AlignHCenter | Qt::AlignVCenter, l);
            y += lineHeight;
        }
    }
};

QIcon fallbackIconFor(ShareEntry::Kind kind) {
    if (kind == ShareEntry::Kind::Monitor)
        return QIcon::fromTheme(QStringLiteral("video-display"),
                                QIcon::fromTheme(QStringLiteral("computer")));
    return QIcon::fromTheme(QStringLiteral("preferences-system-windows"),
                            QIcon::fromTheme(QStringLiteral("application-x-executable")));
}

QScreen *findScreen(const QString &name) {
    for (QScreen *s : QGuiApplication::screens()) {
        if (s->name() == name)
            return s;
    }
    return nullptr;
}

QString formatMonitorLabel(const ShareEntry &entry) {
    QString label = entry.name;
    if (QScreen *s = findScreen(entry.name)) {
        const QSize px = s->size() * s->devicePixelRatio();
        label += QStringLiteral(" (%1×%2)").arg(px.width()).arg(px.height());
    }
    if (!entry.detail.isEmpty() && entry.detail != QLatin1String("(null)"))
        label += QLatin1Char('\n') + entry.detail;
    return label;
}

} // namespace

QList<ShareEntry> parseShareEntries(const QByteArray &input) {
    QList<ShareEntry> entries;
    const QString text = QString::fromUtf8(input);
    for (QString line : text.split(QLatin1Char('\n'))) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        if (line.isEmpty())
            continue;

        ShareEntry entry;
        entry.rawLine = line;
        if (line.startsWith(QLatin1String("Monitor: "))) {
            entry.kind = ShareEntry::Kind::Monitor;
            const QString rest = line.mid(9);
            const qsizetype sp = rest.indexOf(QLatin1Char(' '));
            if (sp < 0) {
                entry.name = rest;
            } else {
                entry.name = rest.left(sp);
                entry.detail = rest.mid(sp + 1).trimmed();
            }
        } else if (line.startsWith(QLatin1String("Window: "))) {
            entry.kind = ShareEntry::Kind::Window;
            const QString rest = line.mid(8);
            const qsizetype open = rest.lastIndexOf(QLatin1String(" ("));
            if (open >= 0 && rest.endsWith(QLatin1Char(')'))) {
                entry.name = rest.left(open);
                entry.detail = rest.mid(open + 2, rest.size() - open - 3);
            } else {
                entry.name = rest;
            }
        } else {
            entry.kind = ShareEntry::Kind::Other;
            entry.name = line;
        }
        entries.append(entry);
    }
    return entries;
}

SharePicker::SharePicker(const QList<ShareEntry> &entries, QWidget *parent)
    : QDialog(parent) {
    setWindowTitle(tr("Share Screen"));
    setMinimumSize(480, 340);

    QList<ShareEntry> monitors;
    QList<ShareEntry> windows;
    for (const ShareEntry &e : entries) {
        if (e.kind == ShareEntry::Kind::Monitor)
            monitors.append(e);
        else
            windows.append(e);
    }

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(10);

    QString prompt;
    if (!monitors.isEmpty() && !windows.isEmpty())
        prompt = tr("Choose a screen or window to share:");
    else if (!monitors.isEmpty())
        prompt = tr("Choose a screen to share:");
    else
        prompt = tr("Choose a window to share:");
    layout->addWidget(new QLabel(prompt, this));

    const qreal dpr = devicePixelRatioF();
    auto populateMonitors = [&] {
        m_monitorList = createListWidget();
        for (const ShareEntry &e : monitors) {
            auto *item = new QListWidgetItem(m_monitorList);
            item->setText(formatMonitorLabel(e));
            item->setToolTip(e.detail.isEmpty() ? e.name : e.name + QStringLiteral(" — ") + e.detail);
            item->setData(Qt::UserRole, e.rawLine);
            item->setData(kPreviewRole, renderThumbnail({}, fallbackIconFor(e.kind), palette(), dpr));
            m_monitorItems.insert(e.name, item);
        }
        if (m_monitorList->count() > 0)
            m_monitorList->setCurrentRow(0);
    };

    auto populateWindows = [&] {
        m_windowList = createListWidget();
        for (const ShareEntry &e : windows) {
            auto *item = new QListWidgetItem(m_windowList);
            const QString title = e.name.isEmpty() ? tr("Untitled window") : e.name;
            item->setText(title);
            item->setToolTip(title);
            item->setData(Qt::UserRole, e.rawLine);
            item->setData(kPreviewRole, renderThumbnail({}, fallbackIconFor(e.kind), palette(), dpr));
            if (!e.detail.isEmpty())
                m_windowItems.insert(e.detail, item);
        }
        if (m_windowList->count() > 0)
            m_windowList->setCurrentRow(0);
    };

    if (!monitors.isEmpty() && !windows.isEmpty()) {
        populateMonitors();
        populateWindows();
        m_tabs = new QTabWidget(this);
        m_tabs->addTab(m_monitorList, tr("Screens (%1)").arg(monitors.size()));
        m_tabs->addTab(m_windowList, tr("Windows (%1)").arg(windows.size()));
        connect(m_tabs, &QTabWidget::currentChanged, this, [this] {
            if (QListWidget *list = activeList()) {
                if (!list->currentItem() && list->count() > 0)
                    list->setCurrentRow(0);
            }
            updateShareButton();
        });
        layout->addWidget(m_tabs, 1);
    } else if (!monitors.isEmpty()) {
        populateMonitors();
        layout->addWidget(m_monitorList, 1);
    } else {
        populateWindows();
        layout->addWidget(m_windowList, 1);
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_shareButton = buttons->addButton(tr("Share"), QDialogButtonBox::AcceptRole);
    m_shareButton->setDefault(true);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    updateShareButton();
    if (QListWidget *list = activeList())
        list->setFocus();

    const int maxItems = qMax(monitors.size(), windows.size());
    resize(maxItems <= 2 ? QSize(560, 360) : QSize(800, 520));

    if (!m_windowItems.isEmpty()) {
        m_extList = new ExtForeignToplevelList(this);
        connect(m_extList, &ExtForeignToplevelList::toplevelCreated, this, [this](ExtForeignToplevelHandle *h) {
            connect(h, &ExtForeignToplevelHandle::ready, this, [this](ExtForeignToplevelHandle *ready) {
                const QString id = ready->identifier();
                if (id.isEmpty())
                    return;
                m_handlesById.insert(id, ready);
                if (m_captureReady)
                    grabWindowThumbnail(id, ready);
            });
            connect(h, &ExtForeignToplevelHandle::closed, this, [this, h] {
                if (!h->identifier().isEmpty())
                    m_handlesById.remove(h->identifier());
            });
        });
    }

    // Give preloaded ext-image-copy-capture globals a pass to bind before grabbing.
    QTimer::singleShot(120, this, &SharePicker::populateThumbnails);
}

SharePicker::~SharePicker() {
    if (m_extList)
        m_extList->release();
}

QString SharePicker::selectedLine() const {
    QListWidget *list = activeList();
    if (!list || !list->currentItem())
        return {};
    return list->currentItem()->data(Qt::UserRole).toString();
}

QListWidget *SharePicker::createListWidget() {
    auto *list = new QListWidget(this);
    list->setItemDelegate(new CardDelegate(list));
    list->setViewMode(QListView::IconMode);
    list->setResizeMode(QListView::Adjust);
    list->setMovement(QListView::Static);
    list->setFlow(QListView::LeftToRight);
    list->setWrapping(true);
    list->setUniformItemSizes(true);
    list->setSelectionMode(QAbstractItemView::SingleSelection);
    list->setMouseTracking(true);
    list->setGridSize(kCardSize);
    list->setSpacing(4);
    connect(list, &QListWidget::currentItemChanged, this, [this] { updateShareButton(); });
    connect(list, &QListWidget::itemDoubleClicked, this, [this] { accept(); });
    return list;
}

QListWidget *SharePicker::activeList() const {
    if (m_tabs)
        return qobject_cast<QListWidget *>(m_tabs->currentWidget());
    return m_monitorList ? m_monitorList : m_windowList;
}

void SharePicker::populateThumbnails() {
    m_captureReady = true;

    if (ToplevelCapture::isOutputSupported()) {
        for (auto it = m_monitorItems.cbegin(); it != m_monitorItems.cend(); ++it) {
            QScreen *screen = findScreen(it.key());
            QListWidgetItem *item = it.value();
            if (!screen)
                continue;
            ScreenGrab *grab = ScreenGrab::grabOutput(screen, this);
            connect(grab, &ScreenGrab::finished, this, [this, item](const QImage &img) {
                if (!img.isNull())
                    setThumbnail(item, img, ShareEntry::Kind::Monitor);
            });
        }
    }

    if (ToplevelCapture::isSupported()) {
        for (auto it = m_handlesById.cbegin(); it != m_handlesById.cend(); ++it)
            grabWindowThumbnail(it.key(), it.value());
    }
}

void SharePicker::grabWindowThumbnail(const QString &identifier, ExtForeignToplevelHandle *handle) {
    if (!handle || !ToplevelCapture::isSupported())
        return;
    QListWidgetItem *item = m_windowItems.value(identifier);
    if (!item)
        return;
    ScreenGrab *grab = ScreenGrab::grabWindow(handle, this);
    connect(grab, &ScreenGrab::finished, this, [this, item](const QImage &img) {
        if (!img.isNull())
            setThumbnail(item, img, ShareEntry::Kind::Window);
    });
}

void SharePicker::setThumbnail(QListWidgetItem *item, const QImage &image, ShareEntry::Kind kind) {
    item->setData(kPreviewRole, renderThumbnail(image, fallbackIconFor(kind), palette(), devicePixelRatioF()));
}

void SharePicker::updateShareButton() {
    if (!m_shareButton)
        return;
    QListWidget *list = activeList();
    m_shareButton->setEnabled(list && list->currentItem() != nullptr);
}
