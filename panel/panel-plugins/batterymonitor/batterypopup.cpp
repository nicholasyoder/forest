// SPDX-License-Identifier: LGPL-3.0-or-later

#include "batterypopup.h"

#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QProgressBar>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QtMath>

namespace {

QIcon firstThemeIcon(const QStringList &names) {
    for (const QString &name : names) {
        if (!name.isEmpty() && QIcon::hasThemeIcon(name))
            return QIcon::fromTheme(name);
    }
    return QIcon();
}

// Re-elides on QSS font/style changes so bold labels measure with their final font.
class ElidedLabel : public QLabel {
public:
    ElidedLabel(const QString &fullText, int maxWidth, QWidget *parent = nullptr)
        : QLabel(parent), m_fullText(fullText), m_maxWidth(maxWidth) {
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
        const QString elided = fontMetrics().elidedText(m_fullText, Qt::ElideRight, m_maxWidth);
        if (text() != elided)
            setText(elided);
        setToolTip(elided != m_fullText ? m_fullText : QString());
    }

    QString m_fullText;
    int m_maxWidth;
};

QString barLevelProperty(const BatteryInfo &info, int lowThreshold, int criticalThreshold) {
    if (info.isCharging() || info.isFullyCharged())
        return QStringLiteral("normal");
    if (info.isCoarse()) {
        if (info.batteryLevel == BatteryInfo::CoarseCritical)
            return QStringLiteral("critical");
        if (info.batteryLevel == BatteryInfo::CoarseLow)
            return QStringLiteral("low");
        return QStringLiteral("normal");
    }
    if (info.percentage <= criticalThreshold || info.warningLevel >= BatteryInfo::WarningCritical)
        return QStringLiteral("critical");
    if (info.percentage <= lowThreshold || info.warningLevel == BatteryInfo::WarningLow)
        return QStringLiteral("low");
    return QStringLiteral("normal");
}

class BatteryRow : public QFrame {
public:
    BatteryRow(const BatteryInfo &info, int systemIndex, int systemCount,
               int lowThreshold, int criticalThreshold, QWidget *parent = nullptr)
        : QFrame(parent) {
        setObjectName(QStringLiteral("batteryRow"));

        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(8, 6, 8, 6);
        row->setSpacing(10);

        auto *iconLabel = new QLabel(this);
        iconLabel->setFixedSize(24, 24);
        const QIcon icon = firstThemeIcon(info.deviceIconCandidates());
        iconLabel->setPixmap(icon.pixmap(24, 24));
        row->addWidget(iconLabel, 0, Qt::AlignVCenter);

        auto *textCol = new QVBoxLayout;
        textCol->setContentsMargins(0, 0, 0, 0);
        textCol->setSpacing(3);

        auto *topLine = new QHBoxLayout;
        topLine->setContentsMargins(0, 0, 0, 0);
        topLine->setSpacing(8);

        auto *nameLabel = new ElidedLabel(info.displayName(systemIndex, systemCount), 185, this);
        nameLabel->setObjectName(QStringLiteral("batteryName"));
        topLine->addWidget(nameLabel, 1);

        auto *levelLabel = new QLabel(info.levelText(), this);
        levelLabel->setObjectName(QStringLiteral("batteryPercent"));
        levelLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        topLine->addWidget(levelLabel, 0);

        textCol->addLayout(topLine);

        const QString status = info.statusText();
        if (!status.isEmpty()) {
            auto *subLabel = new QLabel(status, this);
            subLabel->setObjectName(QStringLiteral("batterySubtitle"));
            textCol->addWidget(subLabel);
        }

        auto *bar = new QProgressBar(this);
        bar->setObjectName(QStringLiteral("batteryBar"));
        bar->setProperty("level", barLevelProperty(info, lowThreshold, criticalThreshold));
        bar->setRange(0, 100);
        bar->setValue(qBound(0, qRound(info.effectivePercentage()), 100));
        bar->setTextVisible(false);
        bar->setFixedHeight(4);
        textCol->addWidget(bar);

        row->addLayout(textCol, 1);
    }
};

} // namespace

BatteryPopup::BatteryPopup(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("batteryPopup"));
    setMinimumWidth(280);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(4);

    m_emptyLabel = new QLabel(tr("No batteries found"), this);
    m_emptyLabel->setObjectName(QStringLiteral("batteryEmptyLabel"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(m_emptyLabel);

    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("batteryScroll"));
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setMaximumHeight(360);

    m_listContainer = new QWidget(m_scroll);
    m_listContainer->setObjectName(QStringLiteral("batteryList"));
    m_listLayout = new QVBoxLayout(m_listContainer);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    m_listLayout->setSpacing(2);
    m_scroll->setWidget(m_listContainer);

    root->addWidget(m_scroll);
    m_scroll->hide();
}

void BatteryPopup::setDevices(const QList<BatteryInfo> &systemBatteries,
                              const QList<BatteryInfo> &peripheralBatteries,
                              int lowThreshold,
                              int criticalThreshold) {
    while (QLayoutItem *child = m_listLayout->takeAt(0)) {
        if (QWidget *w = child->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete child;
    }

    if (systemBatteries.isEmpty() && peripheralBatteries.isEmpty()) {
        m_scroll->hide();
        m_emptyLabel->show();
        adjustSize();
        return;
    }

    const bool showHeaders = !systemBatteries.isEmpty() && !peripheralBatteries.isEmpty();
    if (!systemBatteries.isEmpty()) {
        if (showHeaders)
            addSectionHeader(tr("System"));
        for (int i = 0; i < systemBatteries.size(); ++i)
            addRow(systemBatteries.at(i), i, systemBatteries.size(), lowThreshold, criticalThreshold);
    }
    if (!peripheralBatteries.isEmpty()) {
        if (showHeaders)
            addSectionHeader(tr("Devices"));
        for (const BatteryInfo &dev : peripheralBatteries)
            addRow(dev, 0, 1, lowThreshold, criticalThreshold);
    }

    m_emptyLabel->hide();
    m_scroll->show();
    m_listLayout->invalidate();
    m_listLayout->activate();
    const int contentHeight = m_listLayout->sizeHint().height();
    m_scroll->setFixedHeight(qBound(1, contentHeight + 4, 360));
    m_scroll->updateGeometry();
    updateGeometry();
    adjustSize();
}

void BatteryPopup::addSectionHeader(const QString &title) {
    auto *label = new QLabel(title, m_listContainer);
    label->setObjectName(QStringLiteral("batterySectionHeader"));
    m_listLayout->addWidget(label);
    label->show();
}

void BatteryPopup::addRow(const BatteryInfo &info, int systemIndex, int systemCount,
                          int lowThreshold, int criticalThreshold) {
    auto *row = new BatteryRow(info, systemIndex, systemCount, lowThreshold, criticalThreshold,
                               m_listContainer);
    m_listLayout->addWidget(row);
    row->show();
}
