// SPDX-License-Identifier: LGPL-3.0-or-later

#include "cpupopup.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QVBoxLayout>

#include "graphwidget.h"

namespace {

constexpr int kMaxScrollHeight = 340;
constexpr int kTotalGraphHeight = 52;
constexpr int kCoreGraphHeight = 34;

QFrame *makeGraphFrame(graphwidget *graph, int height, int historyCap, QWidget *parent)
{
    graph->setFixedHeight(height);
    graph->setSampleStep(2.0);
    graph->setHistoryCapacity(historyCap);
    graph->setShowGrid(true);

    auto *frame = new QFrame(parent);
    frame->setObjectName(QStringLiteral("monitorGraphFrame"));
    auto *layout = new QVBoxLayout(frame);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(graph);
    return frame;
}

int columnCountForCores(int count)
{
    if (count >= 13)
        return 4;
    if (count >= 9)
        return 3;
    return 2;
}

int popupWidthForColumns(int columns)
{
    if (columns >= 4)
        return 440;
    if (columns == 3)
        return 390;
    return 340;
}

QString formatPercent(qreal fraction)
{
    return QStringLiteral("%1%").arg(qBound(0, qRound(fraction * 100.0), 100));
}

} // namespace

CpuPopup::CpuPopup(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("monitorPopup"));
    setFixedWidth(popupWidthForColumns(2));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(6);

    auto *totalCard = new QFrame(this);
    totalCard->setObjectName(QStringLiteral("monitorRow"));
    auto *totalLayout = new QVBoxLayout(totalCard);
    totalLayout->setContentsMargins(6, 4, 6, 4);
    totalLayout->setSpacing(4);

    auto *topLine = new QHBoxLayout;
    topLine->setContentsMargins(0, 0, 0, 0);
    topLine->setSpacing(8);

    auto *title = new QLabel(tr("CPU"), totalCard);
    title->setObjectName(QStringLiteral("monitorTitle"));
    topLine->addWidget(title, 1);

    m_totalValue = new QLabel(QStringLiteral("0%"), totalCard);
    m_totalValue->setObjectName(QStringLiteral("monitorValue"));
    m_totalValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    topLine->addWidget(m_totalValue, 0);
    totalLayout->addLayout(topLine);

    m_subtitle = new QLabel(totalCard);
    m_subtitle->setObjectName(QStringLiteral("monitorSubtitle"));
    m_subtitle->hide();
    totalLayout->addWidget(m_subtitle);

    m_totalGraph = new graphwidget(totalCard);
    m_totalGraph->setupgraphs({m_fgColor}, m_bgColor);
    totalLayout->addWidget(makeGraphFrame(m_totalGraph, kTotalGraphHeight, 240, totalCard));

    root->addWidget(totalCard);

    m_coresHeader = new QLabel(tr("Cores"), this);
    m_coresHeader->setObjectName(QStringLiteral("monitorSectionHeader"));
    m_coresHeader->setIndent(0); // avoid QLabel's extra auto-indent when QSS padding gives a frameWidth
    m_coresHeader->hide();
    root->addWidget(m_coresHeader);

    m_scroll = new QScrollArea(this);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setWidgetResizable(true);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_scroll->hide();

    m_coresContainer = new QWidget(m_scroll);
    m_coresContainer->setObjectName(QStringLiteral("monitorList"));
    m_coresGrid = new QGridLayout(m_coresContainer);
    m_coresGrid->setContentsMargins(6, 2, 6, 4);
    m_coresGrid->setHorizontalSpacing(8);
    m_coresGrid->setVerticalSpacing(8);
    m_scroll->setWidget(m_coresContainer);

    root->addWidget(m_scroll);
}

void CpuPopup::setColors(const QColor &foreground, const QColor &background)
{
    m_fgColor = foreground;
    m_bgColor = background;
    m_totalGraph->setupgraphs({m_fgColor}, m_bgColor);
    for (const CoreTile &tile : std::as_const(m_coreTiles))
        tile.graph->setupgraphs({m_fgColor}, m_bgColor);
}

bool CpuPopup::ensureCores(const QList<int> &coreIds)
{
    if (coreIds == m_coreIds)
        return false;
    rebuildCores(coreIds);
    return true;
}

void CpuPopup::rebuildCores(const QList<int> &coreIds)
{
    m_coreIds = coreIds;
    m_coreTiles.clear();

    while (QLayoutItem *item = m_coresGrid->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }

    if (coreIds.size() <= 1) {
        m_coresHeader->hide();
        m_scroll->hide();
        setFixedWidth(popupWidthForColumns(2));
        adjustSize();
        return;
    }

    const int cols = columnCountForCores(coreIds.size());
    setFixedWidth(popupWidthForColumns(cols));
    m_coresHeader->setText(tr("Cores (%1)").arg(coreIds.size()));
    m_coresHeader->show();

    for (int i = 0; i < coreIds.size(); ++i) {
        const int coreId = coreIds[i];
        auto *card = new QWidget(m_coresContainer);

        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(0, 0, 0, 0);
        cardLayout->setSpacing(3);

        auto *header = new QHBoxLayout;
        header->setContentsMargins(0, 0, 0, 0);
        header->setSpacing(4);

        auto *nameLabel = new QLabel(tr("Core %1").arg(coreId), card);
        nameLabel->setObjectName(QStringLiteral("monitorItemTitle"));
        header->addWidget(nameLabel, 1);

        auto *valLabel = new QLabel(QStringLiteral("0%"), card);
        valLabel->setObjectName(QStringLiteral("monitorItemValue"));
        valLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        header->addWidget(valLabel, 0);
        cardLayout->addLayout(header);

        auto *g = new graphwidget(card);
        g->setupgraphs({m_fgColor}, m_bgColor);
        cardLayout->addWidget(makeGraphFrame(g, kCoreGraphHeight, 160, card));

        m_coresGrid->addWidget(card, i / cols, i % cols);
        m_coreTiles.insert(coreId, {valLabel, g});
    }

    for (int c = 0; c < cols; ++c)
        m_coresGrid->setColumnStretch(c, 1);

    m_scroll->show();
    updateScrollHeight();
}

void CpuPopup::updateScrollHeight()
{
    m_coresGrid->invalidate();
    m_coresGrid->activate();
    const int contentHeight = m_coresContainer->sizeHint().height();
    m_scroll->setFixedHeight(qBound(1, contentHeight + 2, kMaxScrollHeight));
    m_scroll->updateGeometry();
    updateGeometry();
    adjustSize();
}

void CpuPopup::addSample(qreal totalUsage, const QList<QPair<int, qreal>> &coreUsages)
{
    m_totalValue->setText(formatPercent(totalUsage));
    m_totalGraph->updategraph({totalUsage});

    for (const auto &entry : coreUsages) {
        auto it = m_coreTiles.constFind(entry.first);
        if (it != m_coreTiles.constEnd()) {
            it->valueLabel->setText(formatPercent(entry.second));
            it->graph->updategraph({entry.second});
        }
    }
}

void CpuPopup::setSubtitle(const QString &text)
{
    m_subtitle->setText(text);
    m_subtitle->setVisible(!text.isEmpty());
}
