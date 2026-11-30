// SPDX-License-Identifier: LGPL-3.0-or-later

#include "devicespopup.h"
#include "mountsconfig.h"

#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMouseEvent>
#include <QProgressBar>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QIcon firstThemeIcon(const QStringList &names) {
    for (const QString &name : names) {
        if (!name.isEmpty() && QIcon::hasThemeIcon(name))
            return QIcon::fromTheme(name);
    }
    return QIcon();
}

// Re-elides on QSS font/style changes so bold/resized labels measure with their final font.
class ElidedLabel : public QLabel {
public:
    ElidedLabel(const QString &fullText, Qt::TextElideMode mode, int maxWidth, QWidget *parent = nullptr)
        : QLabel(parent), m_fullText(fullText), m_mode(mode), m_maxWidth(maxWidth) {
        updateElision();
    }

    void setAutoToolTip(bool enable) {
        m_autoToolTip = enable;
        if (m_autoToolTip)
            setToolTip(m_elided ? m_fullText : QString());
    }

protected:
    void changeEvent(QEvent *event) override {
        QLabel::changeEvent(event);
        if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
            updateElision();
    }

private:
    void updateElision() {
        const QString elided = fontMetrics().elidedText(m_fullText, m_mode, m_maxWidth);
        m_elided = (elided != m_fullText);
        if (text() != elided)
            setText(elided);
        if (m_autoToolTip)
            setToolTip(m_elided ? m_fullText : QString());
    }

    QString m_fullText;
    Qt::TextElideMode m_mode;
    int m_maxWidth;
    bool m_elided = false;
    bool m_autoToolTip = false;
};

class DeviceRow : public QFrame {
    Q_OBJECT

public:
    explicit DeviceRow(const mounts::MountItem &item, QWidget *parent = nullptr)
        : QFrame(parent), m_id(item.id), m_clickable((item.mounted || item.canMount) && !item.busy) {
        setObjectName(QStringLiteral("deviceRow"));
        setAttribute(Qt::WA_Hover);
        if (m_clickable)
            setCursor(Qt::PointingHandCursor);

        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(8, 6, 8, 6);
        row->setSpacing(10);

        auto *iconLabel = new QLabel(this);
        iconLabel->setFixedSize(24, 24);
        const QIcon devIcon = firstThemeIcon({
            item.icon,
            item.isNetwork() ? QStringLiteral("folder-remote") : QStringLiteral("drive-removable-media"),
            QStringLiteral("drive-harddisk")
        });
        iconLabel->setPixmap(devIcon.pixmap(24, 24));
        row->addWidget(iconLabel, 0, Qt::AlignVCenter);

        auto *textCol = new QVBoxLayout;
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(2);

        auto *nameLabel = new ElidedLabel(item.name, Qt::ElideRight, 210, this);
        nameLabel->setObjectName(QStringLiteral("deviceName"));
        nameLabel->setAutoToolTip(true);
        textCol->addWidget(nameLabel);

        const QString subText = item.busy ? tr("Working...") : item.subtitle;
        if (!subText.isEmpty()) {
            const Qt::TextElideMode mode = item.isNetwork() ? Qt::ElideMiddle : Qt::ElideRight;
            auto *subLabel = new ElidedLabel(subText, mode, 210, this);
            subLabel->setObjectName(QStringLiteral("deviceSubtitle"));
            if (item.kind == QLatin1String("sshfs")) {
                const QString target = !item.mountPath.isEmpty() ? item.mountPath : item.configuredMountPoint;
                if (!item.uri.isEmpty() && !target.isEmpty())
                    subLabel->setToolTip(QStringLiteral("%1 → %2").arg(item.uri, target));
                else if (!item.uri.isEmpty())
                    subLabel->setToolTip(item.uri);
                else
                    subLabel->setAutoToolTip(true);
            } else if (item.isNetwork() && !item.mounted && !item.uri.isEmpty()) {
                subLabel->setToolTip(mounts::sanitizeUri(item.uri));
            } else {
                subLabel->setAutoToolTip(true);
            }
            textCol->addWidget(subLabel);
        }

        if (item.mounted && item.totalBytes > 0 && item.freeBytes >= 0) {
            const qint64 used = qMax<qint64>(0, item.totalBytes - item.freeBytes);
            const int pct = qBound(0, static_cast<int>((used * 100) / item.totalBytes), 100);
            auto *bar = new QProgressBar(this);
            bar->setObjectName(QStringLiteral("deviceUsageBar"));
            bar->setRange(0, 100);
            bar->setValue(pct);
            bar->setTextVisible(false);
            bar->setFixedHeight(4);
            textCol->addWidget(bar);
        }

        row->addLayout(textCol, 1);

        auto addActionButton = [this, row, &item](const QStringList &icons, const QString &tip,
                                                  auto signalFn, bool enabled = true) {
            auto *btn = new QToolButton(this);
            btn->setObjectName(QStringLiteral("deviceActionButton"));
            btn->setAutoRaise(true);
            btn->setIcon(firstThemeIcon(icons));
            btn->setIconSize(QSize(16, 16));
            btn->setToolTip(tip);
            btn->setEnabled(enabled && !item.busy);
            btn->setCursor(Qt::ArrowCursor);
            connect(btn, &QToolButton::clicked, this, [this, signalFn] { (this->*signalFn)(m_id); });
            row->addWidget(btn, 0, Qt::AlignVCenter);
        };

        if (!item.mounted && item.canMount) {
            const bool locked = (item.kind == QLatin1String("encrypted"));
            const QStringList icons = locked
                ? QStringList{QStringLiteral("object-unlocked"), QStringLiteral("udiskie-unlock"),
                              QStringLiteral("unlock")}
                : (item.isNetwork()
                       ? QStringList{QStringLiteral("network-connect"), QStringLiteral("media-mount"),
                                     QStringLiteral("go-up")}
                       : QStringList{QStringLiteral("media-mount"), QStringLiteral("udiskie-mount"),
                                     QStringLiteral("go-up"), QStringLiteral("drive-removable-media")});
            const QString tip = locked ? tr("Unlock")
                                       : (item.isNetwork() ? tr("Connect") : tr("Mount"));
            addActionButton(icons, tip, &DeviceRow::mountClicked);
        }

        if (item.canEject) {
            addActionButton(
                {QStringLiteral("media-eject"), QStringLiteral("udiskie-eject")},
                item.kind == QLatin1String("optical") ? tr("Eject") : tr("Safely remove"),
                &DeviceRow::ejectClicked);
        } else if (item.mounted) {
            addActionButton(
                {QStringLiteral("media-eject"), QStringLiteral("udiskie-unmount")},
                item.canUnmount ? (item.isNetwork() ? tr("Disconnect") : tr("Unmount"))
                                : tr("Cannot be unmounted"),
                &DeviceRow::unmountClicked,
                item.canUnmount);
        }
    }

signals:
    void openClicked(const QString &id);
    void mountClicked(const QString &id);
    void unmountClicked(const QString &id);
    void ejectClicked(const QString &id);

protected:
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && m_clickable && isEnabled() && rect().contains(event->pos())) {
            emit openClicked(m_id);
            event->accept();
            return;
        }
        QFrame::mouseReleaseEvent(event);
    }

private:
    QString m_id;
    bool m_clickable = false;
};

} // namespace

DevicesPopup::DevicesPopup(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("devicesPopup"));
    setMinimumWidth(300);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(4);

    m_emptyLabel = new QLabel(tr("No devices connected"), this);
    m_emptyLabel->setObjectName(QStringLiteral("devicesEmptyLabel"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(m_emptyLabel);

    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("devicesScroll"));
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setMaximumHeight(380);

    m_listContainer = new QWidget(m_scroll);
    m_listContainer->setObjectName(QStringLiteral("devicesList"));
    m_listLayout = new QVBoxLayout(m_listContainer);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    m_listLayout->setSpacing(2);
    m_scroll->setWidget(m_listContainer);

    root->addWidget(m_scroll);
    m_scroll->hide();
}

void DevicesPopup::setItems(const QList<mounts::MountItem> &items) {
    while (QLayoutItem *child = m_listLayout->takeAt(0)) {
        if (QWidget *w = child->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete child;
    }

    if (items.isEmpty()) {
        m_scroll->hide();
        m_emptyLabel->show();
        adjustSize();
        return;
    }

    QList<mounts::MountItem> localItems;
    QList<mounts::MountItem> networkItems;
    for (const mounts::MountItem &it : items) {
        if (it.isNetwork())
            networkItems.append(it);
        else
            localItems.append(it);
    }

    const bool showHeaders = !localItems.isEmpty() && !networkItems.isEmpty();
    if (!localItems.isEmpty()) {
        if (showHeaders)
            addSectionHeader(tr("Devices"));
        for (const mounts::MountItem &it : localItems)
            addRow(it);
    }
    if (!networkItems.isEmpty()) {
        if (showHeaders)
            addSectionHeader(tr("Network"));
        for (const mounts::MountItem &it : networkItems)
            addRow(it);
    }

    m_emptyLabel->hide();
    m_scroll->show();
    m_listLayout->invalidate();
    m_listLayout->activate();
    const int contentHeight = m_listLayout->sizeHint().height();
    m_scroll->setFixedHeight(qBound(1, contentHeight + 4, 380));
    m_scroll->updateGeometry();
    updateGeometry();
    adjustSize();
}

void DevicesPopup::addSectionHeader(const QString &title) {
    auto *label = new QLabel(title, m_listContainer);
    label->setObjectName(QStringLiteral("devicesSectionHeader"));
    m_listLayout->addWidget(label);
    label->show();
}

void DevicesPopup::addRow(const mounts::MountItem &item) {
    auto *row = new DeviceRow(item, m_listContainer);
    connect(row, &DeviceRow::openClicked, this, &DevicesPopup::openRequested);
    connect(row, &DeviceRow::mountClicked, this, &DevicesPopup::mountRequested);
    connect(row, &DeviceRow::unmountClicked, this, &DevicesPopup::unmountRequested);
    connect(row, &DeviceRow::ejectClicked, this, &DevicesPopup::ejectRequested);
    m_listLayout->addWidget(row);
    row->show();
}

#include "devicespopup.moc"
