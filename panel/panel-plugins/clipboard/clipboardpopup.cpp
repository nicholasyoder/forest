// SPDX-License-Identifier: LGPL-3.0-or-later

#include "clipboardpopup.h"

#include <QDateTime>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPixmap>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int kPopupWidth = 340;
constexpr int kMaxScrollHeight = 420;
constexpr int kTextPreviewWidth = 236;
constexpr int kSearchDebounceMs = 100;

QIcon firstThemeIcon(const QStringList &names) {
    for (const QString &name : names) {
        if (!name.isEmpty() && QIcon::hasThemeIcon(name))
            return QIcon::fromTheme(name);
    }
    return QIcon();
}

QToolButton *makeToolButton(const QString &objectName, int iconPx, const QString &tip,
                            QWidget *parent, const QIcon &icon = QIcon()) {
    auto *btn = new QToolButton(parent);
    btn->setObjectName(objectName);
    btn->setAutoRaise(true);
    btn->setIconSize(QSize(iconPx, iconPx));
    btn->setFocusPolicy(Qt::NoFocus);
    if (!icon.isNull())
        btn->setIcon(icon);
    if (!tip.isEmpty())
        btn->setToolTip(tip);
    return btn;
}

QString formatByteSize(qint64 bytes) {
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', bytes < 10240 ? 1 : 0));
    return QStringLiteral("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 1));
}

QString formatRelativeTime(qint64 timestampMs) {
    if (timestampMs <= 0)
        return {};
    const qint64 secs = qMax<qint64>(0, (QDateTime::currentMSecsSinceEpoch() - timestampMs) / 1000);
    if (secs < 60)
        return ClipboardPopup::tr("Just now");
    if (secs < 3600)
        return ClipboardPopup::tr("%1m ago").arg(secs / 60);
    if (secs < 86400)
        return ClipboardPopup::tr("%1h ago").arg(secs / 3600);
    return ClipboardPopup::tr("%1d ago").arg(secs / 86400);
}

QString buildMetaText(const clipboard::ClipboardItem &item) {
    QStringList parts;
    if (item.active)
        parts.append(ClipboardPopup::tr("Current"));
    if (item.isText()) {
        if (item.lineCount > 1)
            parts.append(ClipboardPopup::tr("%1 lines").arg(item.lineCount));
        parts.append(ClipboardPopup::tr("%1 chars").arg(item.charCount));
    } else if (item.isImage()) {
        parts.append(QStringLiteral("%1×%2").arg(item.imageWidth).arg(item.imageHeight));
        if (item.byteSize > 0)
            parts.append(formatByteSize(item.byteSize));
    } else if (item.isFiles()) {
        parts.append(item.fileCount == 1 ? ClipboardPopup::tr("1 file")
                                         : ClipboardPopup::tr("%1 files").arg(item.fileCount));
    }
    const QString rel = formatRelativeTime(item.timestamp);
    if (!rel.isEmpty())
        parts.append(rel);
    return parts.join(QStringLiteral(" · "));
}

// Renders up to two cleanly elided lines and re-elides when QSS changes font metrics.
class TwoLineLabel : public QLabel {
public:
    TwoLineLabel(const QString &rawText, int maxWidth, QWidget *parent = nullptr)
        : QLabel(parent), m_rawText(rawText), m_maxWidth(maxWidth) {
        setTextFormat(Qt::PlainText);
        updateElision();
    }

protected:
    void changeEvent(QEvent *event) override {
        QLabel::changeEvent(event);
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
            updateElision();
    }

private:
    void updateElision() {
        const QStringList lines = m_rawText.split(QLatin1Char('\n'));
        QStringList rendered;
        const int count = qMin(2, lines.size());
        for (int i = 0; i < count; ++i)
            rendered.append(fontMetrics().elidedText(lines.at(i), Qt::ElideRight, m_maxWidth));
        const QString finalText = rendered.join(QLatin1Char('\n'));
        if (text() != finalText)
            setText(finalText);
    }

    QString m_rawText;
    int m_maxWidth;
};

} // namespace

class ClipboardRow : public QFrame {
    Q_OBJECT

public:
    explicit ClipboardRow(const clipboard::ClipboardItem &item, QWidget *parent = nullptr)
        : QFrame(parent), m_id(item.id), m_pinned(item.pinned) {
        setObjectName(QStringLiteral("clipboardRow"));
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setProperty("active", item.active);
        setProperty("selected", false);
        if (!item.tooltip.isEmpty())
            setToolTip(item.tooltip);

        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(8, 6, 6, 6);
        row->setSpacing(8);

        auto *contentCol = new QVBoxLayout;
        contentCol->setContentsMargins(0, 0, 0, 0);
        contentCol->setSpacing(3);

        if (item.isImage()) {
            QPixmap pix;
            if (!item.thumbnailPath.isEmpty())
                pix.load(item.thumbnailPath);
            if (!pix.isNull()) {
                auto *thumb = new QLabel(this);
                thumb->setObjectName(QStringLiteral("clipboardThumb"));
                thumb->setPixmap(pix);
                thumb->setFixedSize(pix.size());
                contentCol->addWidget(thumb, 0, Qt::AlignLeft);
            } else {
                auto *fallback = new TwoLineLabel(item.preview, kTextPreviewWidth, this);
                fallback->setObjectName(QStringLiteral("clipboardPreview"));
                contentCol->addWidget(fallback);
            }
        } else if (item.isFiles()) {
            auto *fileRow = new QHBoxLayout;
            fileRow->setContentsMargins(0, 0, 0, 0);
            fileRow->setSpacing(6);
            auto *iconLabel = new QLabel(this);
            iconLabel->setFixedSize(18, 18);
            const QIcon fileIcon = firstThemeIcon({
                item.fileCount > 1 ? QStringLiteral("document-multiple") : QStringLiteral("text-x-generic"),
                QStringLiteral("folder"),
                QStringLiteral("text-x-generic")
            });
            iconLabel->setPixmap(fileIcon.pixmap(18, 18));
            fileRow->addWidget(iconLabel, 0, Qt::AlignVCenter);
            auto *nameLabel = new TwoLineLabel(item.preview, kTextPreviewWidth - 24, this);
            nameLabel->setObjectName(QStringLiteral("clipboardPreview"));
            fileRow->addWidget(nameLabel, 1);
            contentCol->addLayout(fileRow);
        } else {
            auto *previewLabel = new TwoLineLabel(item.preview, kTextPreviewWidth, this);
            previewLabel->setObjectName(QStringLiteral("clipboardPreview"));
            contentCol->addWidget(previewLabel);
        }

        auto *metaLabel = new QLabel(buildMetaText(item), this);
        metaLabel->setObjectName(QStringLiteral("clipboardMeta"));
        contentCol->addWidget(metaLabel);

        row->addLayout(contentCol, 1);

        auto *actions = new QHBoxLayout;
        actions->setContentsMargins(0, 0, 0, 0);
        actions->setSpacing(2);

        const QIcon pinIcon = firstThemeIcon(item.pinned
            ? QStringList{QStringLiteral("window-unpin"), QStringLiteral("pin")}
            : QStringList{QStringLiteral("window-pin"), QStringLiteral("pin")});
        auto *pinBtn = makeToolButton(QStringLiteral("clipboardActionButton"), 14,
                                      item.pinned ? tr("Unpin") : tr("Pin"), this, pinIcon);
        pinBtn->setCursor(Qt::ArrowCursor);
        connect(pinBtn, &QToolButton::clicked, this, [this] { emit pinClicked(m_id, !m_pinned); });
        actions->addWidget(pinBtn, 0, Qt::AlignVCenter);

        auto *delBtn = makeToolButton(QStringLiteral("clipboardActionButton"), 14, tr("Remove"), this,
                                      firstThemeIcon({QStringLiteral("edit-delete"), QStringLiteral("window-close")}));
        delBtn->setCursor(Qt::ArrowCursor);
        connect(delBtn, &QToolButton::clicked, this, [this] { emit removeClicked(m_id); });
        actions->addWidget(delBtn, 0, Qt::AlignVCenter);

        row->addLayout(actions);
    }

    const QString &id() const { return m_id; }

    void setSelected(bool selected) {
        if (property("selected").toBool() == selected)
            return;
        setProperty("selected", selected);
        style()->unpolish(this);
        style()->polish(this);
        update();
    }

signals:
    void activated(const QString &id);
    void pinClicked(const QString &id, bool pinned);
    void removeClicked(const QString &id);

protected:
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && rect().contains(event->pos())) {
            emit activated(m_id);
            event->accept();
            return;
        }
        QFrame::mouseReleaseEvent(event);
    }

private:
    QString m_id;
    bool m_pinned = false;
};

ClipboardPopup::ClipboardPopup(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("clipboardPopup"));
    setFixedWidth(kPopupWidth);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(6);

    auto *header = new QHBoxLayout;
    header->setContentsMargins(0, 0, 0, 0);
    header->setSpacing(4);

    m_searchTimer.setSingleShot(true);
    m_searchTimer.setInterval(kSearchDebounceMs);
    connect(&m_searchTimer, &QTimer::timeout, this, [this] {
        emit searchChanged(m_searchEdit->text());
    });

    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setObjectName(QStringLiteral("clipboardSearch"));
    m_searchEdit->setPlaceholderText(tr("Search clipboard…"));
    m_searchEdit->setClearButtonEnabled(true);
    m_searchEdit->installEventFilter(this);
    connect(m_searchEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        if (text.isEmpty()) {
            m_searchTimer.stop();
            emit searchChanged(text);
        } else {
            m_searchTimer.start();
        }
    });
    header->addWidget(m_searchEdit, 1);

    m_pauseBtn = makeToolButton(QStringLiteral("clipboardHeaderButton"), 16, QString(), this);
    m_pauseBtn->setCheckable(true);
    connect(m_pauseBtn, &QToolButton::toggled, this, &ClipboardPopup::pauseToggled);
    header->addWidget(m_pauseBtn);

    m_clearBtn = makeToolButton(QStringLiteral("clipboardHeaderButton"), 16,
                                tr("Clear unpinned history"), this,
                                firstThemeIcon({QStringLiteral("edit-clear-history"),
                                                QStringLiteral("edit-clear-all"),
                                                QStringLiteral("edit-clear")}));
    connect(m_clearBtn, &QToolButton::clicked, this, &ClipboardPopup::clearRequested);
    header->addWidget(m_clearBtn);

    root->addLayout(header);

    m_pausedBanner = new QLabel(tr("Recording paused"), this);
    m_pausedBanner->setObjectName(QStringLiteral("clipboardPausedBanner"));
    m_pausedBanner->setAlignment(Qt::AlignCenter);
    m_pausedBanner->hide();
    root->addWidget(m_pausedBanner);

    m_emptyLabel = new QLabel(tr("Clipboard is empty"), this);
    m_emptyLabel->setObjectName(QStringLiteral("clipboardEmptyLabel"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(m_emptyLabel);

    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("clipboardScroll"));
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setMaximumHeight(kMaxScrollHeight);
    m_scroll->setFocusPolicy(Qt::NoFocus);

    m_listContainer = new QWidget(m_scroll);
    m_listContainer->setObjectName(QStringLiteral("clipboardList"));
    m_listLayout = new QVBoxLayout(m_listContainer);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    m_listLayout->setSpacing(2);
    m_scroll->setWidget(m_listContainer);

    root->addWidget(m_scroll);
    m_scroll->hide();

    setPaused(false);
}

void ClipboardPopup::setPaused(bool paused) {
    const QSignalBlocker blocker(m_pauseBtn);
    m_pauseBtn->setChecked(paused);
    m_pauseBtn->setIcon(firstThemeIcon(paused
        ? QStringList{QStringLiteral("media-playback-start"), QStringLiteral("media-playback-pause")}
        : QStringList{QStringLiteral("media-playback-pause")}));
    m_pauseBtn->setToolTip(paused ? tr("Resume recording") : tr("Pause recording"));
    m_pausedBanner->setVisible(paused);
    adjustSize();
}

void ClipboardPopup::resetForShow() {
    m_searchTimer.stop();
    if (!m_searchEdit->text().isEmpty()) {
        const QSignalBlocker blocker(m_searchEdit);
        m_searchEdit->clear();
    }
    setSelectedIndex(m_rows.isEmpty() ? -1 : 0);
}

void ClipboardPopup::focusSearch() {
    m_searchEdit->setFocus();
    m_searchEdit->selectAll();
}

QString ClipboardPopup::searchQuery() const {
    return m_searchEdit->text();
}

void ClipboardPopup::setItems(const QList<clipboard::ClipboardItem> &items, bool serviceAvailable) {
    const QString prevSelectedId = (m_selectedIndex >= 0 && m_selectedIndex < m_rows.size())
        ? m_rows.at(m_selectedIndex)->id() : QString();

    m_rows.clear();
    m_selectedIndex = -1;

    while (QLayoutItem *child = m_listLayout->takeAt(0)) {
        if (QWidget *w = child->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete child;
    }

    const bool hasUnpinned = std::any_of(items.cbegin(), items.cend(),
                                         [](const clipboard::ClipboardItem &it) { return !it.pinned; });
    m_clearBtn->setEnabled(serviceAvailable && hasUnpinned);

    if (!serviceAvailable || items.isEmpty()) {
        m_scroll->hide();
        if (!serviceAvailable)
            m_emptyLabel->setText(tr("Clipboard service unavailable"));
        else if (!searchQuery().trimmed().isEmpty())
            m_emptyLabel->setText(tr("No matching items"));
        else
            m_emptyLabel->setText(tr("Clipboard is empty"));
        m_emptyLabel->show();
        updateGeometry();
        adjustSize();
        return;
    }

    QList<clipboard::ClipboardItem> pinnedItems;
    QList<clipboard::ClipboardItem> historyItems;
    for (const clipboard::ClipboardItem &it : items)
        (it.pinned ? pinnedItems : historyItems).append(it);

    const bool showHeaders = !pinnedItems.isEmpty() && !historyItems.isEmpty();
    auto addSection = [&](const QString &title, const QList<clipboard::ClipboardItem> &section) {
        if (section.isEmpty())
            return;
        if (showHeaders)
            addSectionHeader(title);
        for (const clipboard::ClipboardItem &it : section)
            addRow(it);
    };
    addSection(tr("Pinned"), pinnedItems);
    addSection(tr("History"), historyItems);

    m_emptyLabel->hide();
    m_scroll->show();
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    m_listLayout->invalidate();
    m_listLayout->activate();
    const int contentHeight = m_listLayout->sizeHint().height();
    if (contentHeight + 4 > kMaxScrollHeight)
        m_listLayout->setContentsMargins(0, 0, 6, 0);
    m_scroll->setFixedHeight(qBound(1, contentHeight + 4, kMaxScrollHeight));
    m_scroll->updateGeometry();
    updateGeometry();
    adjustSize();

    int nextIdx = 0;
    if (!prevSelectedId.isEmpty()) {
        for (int i = 0; i < m_rows.size(); ++i) {
            if (m_rows.at(i)->id() == prevSelectedId) {
                nextIdx = i;
                break;
            }
        }
    }
    setSelectedIndex(nextIdx);
}

void ClipboardPopup::addSectionHeader(const QString &title) {
    auto *label = new QLabel(title, m_listContainer);
    label->setObjectName(QStringLiteral("clipboardSectionHeader"));
    m_listLayout->addWidget(label);
    label->show();
}

void ClipboardPopup::addRow(const clipboard::ClipboardItem &item) {
    auto *row = new ClipboardRow(item, m_listContainer);
    connect(row, &ClipboardRow::activated, this, &ClipboardPopup::selectRequested);
    connect(row, &ClipboardRow::pinClicked, this, &ClipboardPopup::pinRequested);
    connect(row, &ClipboardRow::removeClicked, this, &ClipboardPopup::removeRequested);
    m_listLayout->addWidget(row);
    row->show();
    m_rows.append(row);
}

void ClipboardPopup::setSelectedIndex(int index) {
    if (m_rows.isEmpty()) {
        m_selectedIndex = -1;
        return;
    }
    index = qBound(0, index, m_rows.size() - 1);
    if (m_selectedIndex >= 0 && m_selectedIndex < m_rows.size())
        m_rows[m_selectedIndex]->setSelected(false);
    m_selectedIndex = index;
    m_rows[m_selectedIndex]->setSelected(true);
    m_scroll->ensureWidgetVisible(m_rows[m_selectedIndex], 0, 20);
}

bool ClipboardPopup::handleNavigationKey(QKeyEvent *event) {
    switch (event->key()) {
    case Qt::Key_Down:
        if (!m_rows.isEmpty())
            setSelectedIndex(m_selectedIndex + 1);
        return true;
    case Qt::Key_Up:
        if (!m_rows.isEmpty())
            setSelectedIndex(m_selectedIndex - 1);
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (m_selectedIndex >= 0 && m_selectedIndex < m_rows.size())
            emit selectRequested(m_rows.at(m_selectedIndex)->id());
        return true;
    case Qt::Key_Delete:
        if ((event->modifiers() & Qt::ShiftModifier) && m_selectedIndex >= 0 && m_selectedIndex < m_rows.size()) {
            emit removeRequested(m_rows.at(m_selectedIndex)->id());
            return true;
        }
        return false;
    case Qt::Key_Escape:
        if (!m_searchEdit->text().isEmpty())
            m_searchEdit->clear();
        else
            emit closeRequested();
        return true;
    default:
        return false;
    }
}

bool ClipboardPopup::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_searchEdit && event->type() == QEvent::KeyPress) {
        if (handleNavigationKey(static_cast<QKeyEvent *>(event)))
            return true;
    }
    return QWidget::eventFilter(watched, event);
}

void ClipboardPopup::keyPressEvent(QKeyEvent *event) {
    if (handleNavigationKey(event)) {
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

#include "clipboardpopup.moc"
