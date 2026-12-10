// SPDX-License-Identifier: LGPL-3.0-or-later

#include "vrampopup.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QStyle>
#include <QVBoxLayout>

#include "graphwidget.h"

namespace {

constexpr int kPopupWidth = 340;
constexpr int kGraphHeight = 52;
constexpr double kTempWarningC = 75.0;
constexpr double kTempCriticalC = 90.0;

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

void setLevelProperty(QLabel *label, const QString &level)
{
    if (label->property("level").toString() == level)
        return;
    label->setProperty("level", level);
    label->style()->unpolish(label);
    label->style()->polish(label);
}

QString formatUsageLine(quint64 used, quint64 total)
{
    const int pct = total > 0
                        ? qBound(0, qRound((static_cast<double>(used) / static_cast<double>(total)) * 100.0), 100)
                        : 0;
    return QStringLiteral("%1 / %2 (%3%)")
        .arg(gpumetrics::formatBytes(used), gpumetrics::formatBytes(total))
        .arg(pct);
}

} // namespace

VramPopup::VramPopup(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("monitorPopup"));
    setFixedWidth(kPopupWidth);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(6);

    m_emptyLabel = new QLabel(tr("No supported GPU found"), this);
    m_emptyLabel->setObjectName(QStringLiteral("monitorEmptyLabel"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->hide();
    root->addWidget(m_emptyLabel);

    m_vramCard = new QFrame(this);
    m_vramCard->setObjectName(QStringLiteral("monitorRow"));
    auto *vramLayout = new QVBoxLayout(m_vramCard);
    vramLayout->setContentsMargins(6, 4, 6, 4);
    vramLayout->setSpacing(4);

    auto *vramTop = new QHBoxLayout;
    vramTop->setContentsMargins(0, 0, 0, 0);
    vramTop->setSpacing(8);

    m_vramTitle = new QLabel(tr("VRAM"), m_vramCard);
    m_vramTitle->setObjectName(QStringLiteral("monitorTitle"));
    vramTop->addWidget(m_vramTitle, 1);

    m_vramValue = new QLabel(m_vramCard);
    m_vramValue->setObjectName(QStringLiteral("monitorValue"));
    m_vramValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    vramTop->addWidget(m_vramValue, 0);
    vramLayout->addLayout(vramTop);

    m_vramSubtitle = new QLabel(m_vramCard);
    m_vramSubtitle->setObjectName(QStringLiteral("monitorSubtitle"));
    m_vramSubtitle->hide();
    vramLayout->addWidget(m_vramSubtitle);

    m_vramGraph = new graphwidget(m_vramCard);
    m_vramGraph->setupgraphs({m_vramColor}, m_bgColor);
    vramLayout->addWidget(makeGraphFrame(m_vramGraph, kGraphHeight, m_vramCard));
    root->addWidget(m_vramCard);

    m_gttCard = new QFrame(this);
    m_gttCard->setObjectName(QStringLiteral("monitorRow"));
    auto *gttLayout = new QVBoxLayout(m_gttCard);
    gttLayout->setContentsMargins(6, 4, 6, 4);
    gttLayout->setSpacing(4);

    auto *gttTop = new QHBoxLayout;
    gttTop->setContentsMargins(0, 0, 0, 0);
    gttTop->setSpacing(8);

    auto *gttTitle = new QLabel(tr("Shared (GTT)"), m_gttCard);
    gttTitle->setObjectName(QStringLiteral("monitorTitle"));
    gttTop->addWidget(gttTitle, 1);

    m_gttValue = new QLabel(m_gttCard);
    m_gttValue->setObjectName(QStringLiteral("monitorValue"));
    m_gttValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    gttTop->addWidget(m_gttValue, 0);
    gttLayout->addLayout(gttTop);

    m_gttSubtitle = new QLabel(m_gttCard);
    m_gttSubtitle->setObjectName(QStringLiteral("monitorSubtitle"));
    gttLayout->addWidget(m_gttSubtitle);

    m_gttGraph = new graphwidget(m_gttCard);
    m_gttGraph->setupgraphs({m_gttColor}, m_bgColor);
    gttLayout->addWidget(makeGraphFrame(m_gttGraph, kGraphHeight, m_gttCard));
    m_gttCard->hide();
    root->addWidget(m_gttCard);

    m_detailsCard = new QFrame(this);
    m_detailsCard->setObjectName(QStringLiteral("monitorRow"));
    auto *detailsLayout = new QVBoxLayout(m_detailsCard);
    detailsLayout->setContentsMargins(6, 4, 6, 4);
    detailsLayout->setSpacing(3);

    m_memClockRow = makeDetailRow(tr("Memory Clock"), m_detailsCard);
    m_memBusyRow = makeDetailRow(tr("Memory Controller"), m_detailsCard);
    m_memTempRow = makeDetailRow(tr("Memory Temp"), m_detailsCard);
    m_tempRow = makeDetailRow(tr("Temperature"), m_detailsCard);
    m_powerRow = makeDetailRow(tr("Power"), m_detailsCard);
    m_gpuUsageRow = makeDetailRow(tr("GPU Usage"), m_detailsCard);

    for (const DetailRow *r : {&m_memClockRow, &m_memBusyRow, &m_memTempRow,
                               &m_tempRow, &m_powerRow, &m_gpuUsageRow})
        detailsLayout->addWidget(r->row);

    m_detailsCard->hide();
    root->addWidget(m_detailsCard);
}

VramPopup::DetailRow VramPopup::makeDetailRow(const QString &label, QWidget *parent)
{
    DetailRow dr;
    dr.row = new QWidget(parent);
    auto *layout = new QHBoxLayout(dr.row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);

    auto *name = new QLabel(label, dr.row);
    name->setObjectName(QStringLiteral("monitorItemTitle"));
    layout->addWidget(name, 1);

    dr.value = new QLabel(dr.row);
    dr.value->setObjectName(QStringLiteral("monitorItemValue"));
    dr.value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    layout->addWidget(dr.value, 0);

    dr.row->hide();
    return dr;
}

void VramPopup::setColors(const QColor &vramColor, const QColor &gttColor, const QColor &background)
{
    m_vramColor = vramColor;
    m_gttColor = gttColor;
    m_bgColor = background;
    m_vramGraph->setupgraphs({m_vramColor}, m_bgColor);
    m_gttGraph->setupgraphs({m_gttColor}, m_bgColor);
}

void VramPopup::clearHistory()
{
    m_vramGraph->clear();
    m_gttGraph->clear();
    for (DetailRow *r : {&m_memClockRow, &m_memBusyRow, &m_memTempRow,
                         &m_tempRow, &m_powerRow, &m_gpuUsageRow}) {
        r->seen = false;
        r->row->hide();
    }
    m_detailsCard->hide();
}

bool VramPopup::setUnavailable(const QString &message)
{
    const bool changed = m_emptyLabel->isHidden() || !m_vramCard->isHidden()
                         || !m_gttCard->isHidden() || !m_detailsCard->isHidden();
    m_emptyLabel->setText(message);
    m_emptyLabel->show();
    m_vramCard->hide();
    m_gttCard->hide();
    m_detailsCard->hide();
    if (changed)
        adjustSize();
    return changed;
}

bool VramPopup::applyPrimaryAndGtt(const QString &deviceName, const gpumetrics::GpuSample &s, bool pushGraph)
{
    bool changed = !m_emptyLabel->isHidden() || m_vramCard->isHidden();
    m_emptyLabel->hide();
    m_vramCard->show();

    const bool hasVram = s.vramUsedBytes && s.vramTotalBytes && *s.vramTotalBytes > 0;
    const bool hasGtt = s.gttUsedBytes && s.gttTotalBytes && *s.gttTotalBytes > 0;

    QString subtitle;
    if (s.suspended) {
        m_vramTitle->setText(tr("VRAM"));
        m_vramValue->setText(tr("Suspended"));
        subtitle = deviceName;
        if (pushGraph)
            m_vramGraph->updategraph({0.0});
    } else if (hasVram) {
        m_vramTitle->setText(tr("VRAM"));
        m_vramValue->setText(formatUsageLine(*s.vramUsedBytes, *s.vramTotalBytes));
        const quint64 freeBytes = (*s.vramTotalBytes > *s.vramUsedBytes) ? (*s.vramTotalBytes - *s.vramUsedBytes) : 0;
        QStringList parts;
        if (!deviceName.isEmpty())
            parts.append(deviceName);
        parts.append(tr("Free: %1").arg(gpumetrics::formatBytes(freeBytes)));
        subtitle = parts.join(QStringLiteral("  ·  "));
        if (pushGraph) {
            const qreal frac = qBound(0.0, static_cast<qreal>(*s.vramUsedBytes) / static_cast<qreal>(*s.vramTotalBytes), 1.0);
            m_vramGraph->updategraph({frac});
        }
    } else if (hasGtt) {
        // Integrated GPUs without dedicated VRAM show shared GPU memory as the primary series.
        m_vramTitle->setText(tr("Shared Memory"));
        m_vramValue->setText(formatUsageLine(*s.gttUsedBytes, *s.gttTotalBytes));
        const quint64 freeBytes = (*s.gttTotalBytes > *s.gttUsedBytes) ? (*s.gttTotalBytes - *s.gttUsedBytes) : 0;
        QStringList parts;
        if (!deviceName.isEmpty())
            parts.append(deviceName);
        parts.append(tr("Free: %1").arg(gpumetrics::formatBytes(freeBytes)));
        subtitle = parts.join(QStringLiteral("  ·  "));
        if (pushGraph) {
            const qreal frac = qBound(0.0, static_cast<qreal>(*s.gttUsedBytes) / static_cast<qreal>(*s.gttTotalBytes), 1.0);
            m_vramGraph->updategraph({frac});
        }
    } else {
        m_vramTitle->setText(tr("VRAM"));
        m_vramValue->setText(tr("Unavailable"));
        subtitle = deviceName;
    }

    const bool hasSub = !subtitle.isEmpty();
    if (hasSub) {
        const QString elided = m_vramSubtitle->fontMetrics().elidedText(subtitle, Qt::ElideRight, kPopupWidth - 20);
        m_vramSubtitle->setText(elided);
        m_vramSubtitle->setToolTip(elided != subtitle ? subtitle : QString());
    }
    if (m_vramSubtitle->isHidden() == hasSub) {
        m_vramSubtitle->setVisible(hasSub);
        changed = true;
    }

    const bool showGttCard = !s.suspended && hasVram && hasGtt;
    if (m_gttCard->isHidden() == showGttCard) {
        m_gttCard->setVisible(showGttCard);
        changed = true;
    }
    if (showGttCard) {
        m_gttValue->setText(formatUsageLine(*s.gttUsedBytes, *s.gttTotalBytes));
        const quint64 gttFree = (*s.gttTotalBytes > *s.gttUsedBytes) ? (*s.gttTotalBytes - *s.gttUsedBytes) : 0;
        m_gttSubtitle->setText(tr("Free: %1").arg(gpumetrics::formatBytes(gttFree)));
        if (pushGraph) {
            const qreal frac = qBound(0.0, static_cast<qreal>(*s.gttUsedBytes) / static_cast<qreal>(*s.gttTotalBytes), 1.0);
            m_gttGraph->updategraph({frac});
        }
    }
    return changed;
}

bool VramPopup::setTempValue(DetailRow &row, std::optional<double> tempC)
{
    if (!tempC) {
        if (row.seen) {
            row.value->setText(QStringLiteral("—"));
            setLevelProperty(row.value, {});
            const bool visChanged = row.row->isHidden();
            row.row->show();
            return visChanged;
        }
        const bool visChanged = !row.row->isHidden();
        row.row->hide();
        return visChanged;
    }
    row.seen = true;
    row.value->setText(QStringLiteral("%1 °C").arg(qRound(*tempC)));
    QString level;
    if (*tempC >= kTempCriticalC)
        level = QStringLiteral("critical");
    else if (*tempC >= kTempWarningC)
        level = QStringLiteral("warning");
    setLevelProperty(row.value, level);
    const bool visChanged = row.row->isHidden();
    row.row->show();
    return visChanged;
}

bool VramPopup::applyDetailRows(const gpumetrics::GpuSample &s)
{
    auto setTextRow = [](DetailRow &r, const QString &text) -> bool {
        const bool hasValue = !text.isEmpty();
        if (hasValue) {
            r.seen = true;
            r.value->setText(text);
        } else if (r.seen) {
            r.value->setText(QStringLiteral("—"));
        }
        const bool show = hasValue || r.seen;
        const bool visChanged = (r.row->isHidden() == show);
        r.row->setVisible(show);
        return visChanged;
    };

    if (s.suspended) {
        const bool changed = !m_detailsCard->isHidden();
        m_detailsCard->hide();
        return changed;
    }

    bool changed = false;
    changed |= setTextRow(m_memClockRow, s.memoryClockMHz ? gpumetrics::formatClockMHz(*s.memoryClockMHz) : QString());
    changed |= setTextRow(m_memBusyRow, s.memBusy
                                            ? QStringLiteral("%1%").arg(qBound(0, qRound(*s.memBusy * 100.0), 100))
                                            : QString());

    changed |= setTempValue(m_memTempRow, s.tempMemoryC);
    const std::optional<double> primaryTemp = s.tempEdgeC ? s.tempEdgeC : s.tempHotspotC;
    changed |= setTempValue(m_tempRow, primaryTemp);

    QString powerText;
    if (s.powerWatts) {
        if (s.powerCapWatts && *s.powerCapWatts > 0.0)
            powerText = QStringLiteral("%1 W / %2 W").arg(*s.powerWatts, 0, 'f', 1).arg(qRound(*s.powerCapWatts));
        else
            powerText = QStringLiteral("%1 W").arg(*s.powerWatts, 0, 'f', 1);
    }
    changed |= setTextRow(m_powerRow, powerText);

    changed |= setTextRow(m_gpuUsageRow, s.gpuUsage
                                             ? QStringLiteral("%1%").arg(qBound(0, qRound(*s.gpuUsage * 100.0), 100))
                                             : QString());

    const bool anyDetail = !m_memClockRow.row->isHidden() || !m_memBusyRow.row->isHidden()
                           || !m_memTempRow.row->isHidden() || !m_tempRow.row->isHidden()
                           || !m_powerRow.row->isHidden() || !m_gpuUsageRow.row->isHidden();
    if (m_detailsCard->isHidden() == anyDetail) {
        m_detailsCard->setVisible(anyDetail);
        changed = true;
    }
    return changed;
}

bool VramPopup::addSample(const QString &deviceName, const gpumetrics::GpuSample &s, bool applyDetails)
{
    bool changed = applyPrimaryAndGtt(deviceName, s, true);
    if (applyDetails)
        changed |= applyDetailRows(s);
    if (changed)
        adjustSize();
    return changed;
}

bool VramPopup::updateDetails(const QString &deviceName, const gpumetrics::GpuSample &s)
{
    bool changed = applyPrimaryAndGtt(deviceName, s, false);
    changed |= applyDetailRows(s);
    if (changed)
        adjustSize();
    return changed;
}
