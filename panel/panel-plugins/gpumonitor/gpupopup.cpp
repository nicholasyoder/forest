// SPDX-License-Identifier: LGPL-3.0-or-later

#include "gpupopup.h"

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

QString formatPercent(qreal fraction)
{
    return QStringLiteral("%1%").arg(qBound(0, qRound(fraction * 100.0), 100));
}

} // namespace

GpuPopup::GpuPopup(QWidget *parent) : QWidget(parent)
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

    m_mainCard = new QFrame(this);
    m_mainCard->setObjectName(QStringLiteral("monitorRow"));
    auto *mainLayout = new QVBoxLayout(m_mainCard);
    mainLayout->setContentsMargins(6, 4, 6, 4);
    mainLayout->setSpacing(4);

    auto *topLine = new QHBoxLayout;
    topLine->setContentsMargins(0, 0, 0, 0);
    topLine->setSpacing(8);

    auto *title = new QLabel(tr("GPU"), m_mainCard);
    title->setObjectName(QStringLiteral("monitorTitle"));
    topLine->addWidget(title, 1);

    m_valueLabel = new QLabel(QStringLiteral("0%"), m_mainCard);
    m_valueLabel->setObjectName(QStringLiteral("monitorValue"));
    m_valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    topLine->addWidget(m_valueLabel, 0);
    mainLayout->addLayout(topLine);

    m_subtitleLabel = new QLabel(m_mainCard);
    m_subtitleLabel->setObjectName(QStringLiteral("monitorSubtitle"));
    m_subtitleLabel->hide();
    mainLayout->addWidget(m_subtitleLabel);

    m_graph = new graphwidget(m_mainCard);
    m_graph->setupgraphs({m_fgColor}, m_bgColor);
    mainLayout->addWidget(makeGraphFrame(m_graph, kGraphHeight, m_mainCard));
    root->addWidget(m_mainCard);

    m_detailsCard = new QFrame(this);
    m_detailsCard->setObjectName(QStringLiteral("monitorRow"));
    auto *detailsLayout = new QVBoxLayout(m_detailsCard);
    detailsLayout->setContentsMargins(6, 4, 6, 4);
    detailsLayout->setSpacing(3);

    m_coreClockRow = makeDetailRow(tr("Core Clock"), m_detailsCard);
    m_memClockRow = makeDetailRow(tr("Memory Clock"), m_detailsCard);
    m_tempRow = makeDetailRow(tr("Temperature"), m_detailsCard);
    m_hotspotRow = makeDetailRow(tr("Hotspot"), m_detailsCard);
    m_memTempRow = makeDetailRow(tr("Memory Temp"), m_detailsCard);
    m_powerRow = makeDetailRow(tr("Power"), m_detailsCard);
    m_fanRow = makeDetailRow(tr("Fan"), m_detailsCard);
    m_vramRow = makeDetailRow(tr("VRAM"), m_detailsCard);

    for (const DetailRow *r : {&m_coreClockRow, &m_memClockRow, &m_tempRow, &m_hotspotRow,
                               &m_memTempRow, &m_powerRow, &m_fanRow, &m_vramRow})
        detailsLayout->addWidget(r->row);

    m_detailsCard->hide();
    root->addWidget(m_detailsCard);
}

GpuPopup::DetailRow GpuPopup::makeDetailRow(const QString &label, QWidget *parent)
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

void GpuPopup::setColors(const QColor &foreground, const QColor &background)
{
    m_fgColor = foreground;
    m_bgColor = background;
    m_graph->setupgraphs({m_fgColor}, m_bgColor);
}

void GpuPopup::clearHistory()
{
    m_graph->clear();
    for (DetailRow *r : {&m_coreClockRow, &m_memClockRow, &m_tempRow, &m_hotspotRow,
                         &m_memTempRow, &m_powerRow, &m_fanRow, &m_vramRow}) {
        r->seen = false;
        r->row->hide();
    }
    m_detailsCard->hide();
}

bool GpuPopup::setUnavailable(const QString &message)
{
    const bool changed = m_emptyLabel->isHidden() || !m_mainCard->isHidden() || !m_detailsCard->isHidden();
    m_emptyLabel->setText(message);
    m_emptyLabel->show();
    m_mainCard->hide();
    m_detailsCard->hide();
    if (changed)
        adjustSize();
    return changed;
}

bool GpuPopup::applyHeader(const QString &deviceName, const gpumetrics::GpuSample &s)
{
    bool changed = !m_emptyLabel->isHidden() || m_mainCard->isHidden();
    m_emptyLabel->hide();
    m_mainCard->show();

    if (s.suspended)
        m_valueLabel->setText(tr("Suspended"));
    else if (s.gpuUsage)
        m_valueLabel->setText(formatPercent(*s.gpuUsage));
    else
        m_valueLabel->setText(tr("Unavailable"));

    const bool hasSub = !deviceName.isEmpty();
    if (hasSub) {
        const QString elided = m_subtitleLabel->fontMetrics().elidedText(deviceName, Qt::ElideRight, kPopupWidth - 20);
        m_subtitleLabel->setText(elided);
        m_subtitleLabel->setToolTip(elided != deviceName ? deviceName : QString());
    }
    if (m_subtitleLabel->isHidden() == hasSub) {
        m_subtitleLabel->setVisible(hasSub);
        changed = true;
    }
    return changed;
}

bool GpuPopup::setTempValue(DetailRow &row, std::optional<double> tempC)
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

bool GpuPopup::applyDetailRows(const gpumetrics::GpuSample &s)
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
    changed |= setTextRow(m_coreClockRow, s.graphicsClockMHz ? gpumetrics::formatClockMHz(*s.graphicsClockMHz) : QString());
    changed |= setTextRow(m_memClockRow, s.memoryClockMHz ? gpumetrics::formatClockMHz(*s.memoryClockMHz) : QString());

    const std::optional<double> primaryTemp = s.tempEdgeC ? s.tempEdgeC : s.tempHotspotC;
    const std::optional<double> hotspotTemp = (s.tempEdgeC && s.tempHotspotC) ? s.tempHotspotC : std::nullopt;

    changed |= setTempValue(m_tempRow, primaryTemp);
    changed |= setTempValue(m_hotspotRow, hotspotTemp);
    changed |= setTempValue(m_memTempRow, s.tempMemoryC);

    QString powerText;
    if (s.powerWatts) {
        if (s.powerCapWatts && *s.powerCapWatts > 0.0)
            powerText = QStringLiteral("%1 W / %2 W").arg(*s.powerWatts, 0, 'f', 1).arg(qRound(*s.powerCapWatts));
        else
            powerText = QStringLiteral("%1 W").arg(*s.powerWatts, 0, 'f', 1);
    }
    changed |= setTextRow(m_powerRow, powerText);

    QString fanText;
    if (s.fanRpm && s.fanPercent && *s.fanRpm > 0)
        fanText = QStringLiteral("%1 RPM (%2%)").arg(*s.fanRpm).arg(*s.fanPercent);
    else if (s.fanRpm)
        fanText = QStringLiteral("%1 RPM").arg(*s.fanRpm);
    else if (s.fanPercent)
        fanText = QStringLiteral("%1%").arg(*s.fanPercent);
    changed |= setTextRow(m_fanRow, fanText);

    QString vramText;
    if (s.vramUsedBytes && s.vramTotalBytes && *s.vramTotalBytes > 0)
        vramText = QStringLiteral("%1 / %2").arg(gpumetrics::formatBytes(*s.vramUsedBytes),
                                                 gpumetrics::formatBytes(*s.vramTotalBytes));
    changed |= setTextRow(m_vramRow, vramText);

    const bool anyDetail = !m_coreClockRow.row->isHidden() || !m_memClockRow.row->isHidden()
                           || !m_tempRow.row->isHidden() || !m_hotspotRow.row->isHidden()
                           || !m_memTempRow.row->isHidden() || !m_powerRow.row->isHidden()
                           || !m_fanRow.row->isHidden() || !m_vramRow.row->isHidden();
    if (m_detailsCard->isHidden() == anyDetail) {
        m_detailsCard->setVisible(anyDetail);
        changed = true;
    }
    return changed;
}

bool GpuPopup::addSample(const QString &deviceName, const gpumetrics::GpuSample &s, bool applyDetails)
{
    bool changed = applyHeader(deviceName, s);
    if (s.gpuUsage)
        m_graph->updategraph({*s.gpuUsage});
    if (applyDetails)
        changed |= applyDetailRows(s);
    if (changed)
        adjustSize();
    return changed;
}

bool GpuPopup::updateDetails(const QString &deviceName, const gpumetrics::GpuSample &s)
{
    bool changed = applyHeader(deviceName, s);
    changed |= applyDetailRows(s);
    if (changed)
        adjustSize();
    return changed;
}
