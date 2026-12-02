// SPDX-License-Identifier: LGPL-3.0-or-later

#include "memorypopup.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

#include "graphwidget.h"

namespace {

constexpr int kPopupWidth = 340;
constexpr int kRamGraphHeight = 56;
constexpr int kSwapGraphHeight = 46;

QFrame *makeGraphFrame(graphwidget *graph, int height, QWidget *parent)
{
    graph->setFixedHeight(height);
    graph->setSampleStep(2.0);
    graph->setHistoryCapacity(240);
    graph->setShowGrid(true);

    auto *frame = new QFrame(parent);
    frame->setObjectName(QStringLiteral("monitorGraphFrame"));
    auto *layout = new QVBoxLayout(frame);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(graph);
    return frame;
}

QString formatKiB(double kib)
{
    if (kib <= 0.0)
        return QStringLiteral("0 MiB");
    if (kib >= 1024.0 * 1024.0)
        return QStringLiteral("%1 GiB").arg(kib / (1024.0 * 1024.0), 0, 'f', 1);
    const double mib = kib / 1024.0;
    if (mib >= 10.0)
        return QStringLiteral("%1 MiB").arg(qRound(mib));
    if (mib >= 1.0)
        return QStringLiteral("%1 MiB").arg(mib, 0, 'f', 1);
    return QStringLiteral("%1 KiB").arg(qRound(kib));
}

QString formatUsageLine(double usedKB, double totalKB)
{
    const int pct = totalKB > 0.0 ? qBound(0, qRound((usedKB / totalKB) * 100.0), 100) : 0;
    return QStringLiteral("%1 / %2 (%3%)").arg(formatKiB(usedKB), formatKiB(totalKB)).arg(pct);
}

} // namespace

MemoryPopup::MemoryPopup(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("monitorPopup"));
    setFixedWidth(kPopupWidth);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(6);

    auto *ramCard = new QFrame(this);
    ramCard->setObjectName(QStringLiteral("monitorRow"));
    auto *ramLayout = new QVBoxLayout(ramCard);
    ramLayout->setContentsMargins(6, 4, 6, 4);
    ramLayout->setSpacing(4);

    auto *ramTop = new QHBoxLayout;
    ramTop->setContentsMargins(0, 0, 0, 0);
    ramTop->setSpacing(8);

    auto *ramTitle = new QLabel(tr("RAM"), ramCard);
    ramTitle->setObjectName(QStringLiteral("monitorTitle"));
    ramTop->addWidget(ramTitle, 1);

    m_ramValue = new QLabel(ramCard);
    m_ramValue->setObjectName(QStringLiteral("monitorValue"));
    m_ramValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    ramTop->addWidget(m_ramValue, 0);
    ramLayout->addLayout(ramTop);

    m_ramSubtitle = new QLabel(ramCard);
    m_ramSubtitle->setObjectName(QStringLiteral("monitorSubtitle"));
    ramLayout->addWidget(m_ramSubtitle);

    m_ramGraph = new graphwidget(ramCard);
    m_ramGraph->setupgraphs({m_ramColor}, m_bgColor);
    ramLayout->addWidget(makeGraphFrame(m_ramGraph, kRamGraphHeight, ramCard));
    root->addWidget(ramCard);

    auto *swapCard = new QFrame(this);
    swapCard->setObjectName(QStringLiteral("monitorRow"));
    auto *swapLayout = new QVBoxLayout(swapCard);
    swapLayout->setContentsMargins(6, 4, 6, 4);
    swapLayout->setSpacing(4);

    auto *swapTop = new QHBoxLayout;
    swapTop->setContentsMargins(0, 0, 0, 0);
    swapTop->setSpacing(8);

    auto *swapTitle = new QLabel(tr("Swap"), swapCard);
    swapTitle->setObjectName(QStringLiteral("monitorTitle"));
    swapTop->addWidget(swapTitle, 1);

    m_swapValue = new QLabel(swapCard);
    m_swapValue->setObjectName(QStringLiteral("monitorValue"));
    m_swapValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    swapTop->addWidget(m_swapValue, 0);
    swapLayout->addLayout(swapTop);

    m_swapSubtitle = new QLabel(swapCard);
    m_swapSubtitle->setObjectName(QStringLiteral("monitorSubtitle"));
    swapLayout->addWidget(m_swapSubtitle);

    m_swapGraph = new graphwidget(swapCard);
    m_swapGraph->setupgraphs({m_swapColor}, m_bgColor);
    m_swapGraphFrame = makeGraphFrame(m_swapGraph, kSwapGraphHeight, swapCard);
    swapLayout->addWidget(m_swapGraphFrame);
    root->addWidget(swapCard);
}

void MemoryPopup::setColors(const QColor &ramColor, const QColor &swapColor, const QColor &background)
{
    m_ramColor = ramColor;
    m_swapColor = swapColor;
    m_bgColor = background;
    m_ramGraph->setupgraphs({m_ramColor}, m_bgColor);
    m_swapGraph->setupgraphs({m_swapColor}, m_bgColor);
}

bool MemoryPopup::addSample(const MemorySample &s)
{
    const double ramUsed = qMax(0.0, s.memTotalKB - s.memAvailableKB);
    const qreal ramFrac = s.memTotalKB > 0.0 ? ramUsed / s.memTotalKB : 0.0;
    m_ramValue->setText(formatUsageLine(ramUsed, s.memTotalKB));
    m_ramSubtitle->setText(tr("Available: %1  ·  Cache: %2")
                               .arg(formatKiB(s.memAvailableKB), formatKiB(s.cacheKB)));
    m_ramGraph->updategraph({ramFrac});

    const bool hasSwap = s.swapTotalKB > 0.0;
    const bool layoutChanged = (hasSwap != m_hasSwap);
    m_hasSwap = hasSwap;

    if (hasSwap) {
        const double swapUsed = qMax(0.0, s.swapTotalKB - s.swapFreeKB);
        const qreal swapFrac = swapUsed / s.swapTotalKB;
        m_swapValue->setText(formatUsageLine(swapUsed, s.swapTotalKB));
        m_swapSubtitle->setText(tr("Free: %1").arg(formatKiB(s.swapFreeKB)));
        m_swapSubtitle->show();
        m_swapGraphFrame->show();
        m_swapGraph->updategraph({swapFrac});
    } else {
        m_swapValue->setText(tr("Not configured"));
        m_swapSubtitle->hide();
        m_swapGraphFrame->hide();
        m_swapGraph->clear();
    }

    if (layoutChanged)
        adjustSize();
    return layoutChanged;
}
