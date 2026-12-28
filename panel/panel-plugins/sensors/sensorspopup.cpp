// SPDX-License-Identifier: LGPL-3.0-or-later

#include "sensorspopup.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QStyle>
#include <QVBoxLayout>

#include "graphwidget.h"
#include "popupscale.h"
#include "popupwidgets.h"

namespace {

constexpr int kHistoryCapacity = 160;

QFrame *makeGraphFrame(graphwidget *graph, QWidget *parent)
{
    graph->setObjectName(QStringLiteral("monitorGraph"));
    graph->setProperty("variant", QStringLiteral("sensor"));
    graph->setHistoryCapacity(kHistoryCapacity);
    graph->setShowGrid(true);

    auto *frame = new QFrame(parent);
    frame->setObjectName(QStringLiteral("monitorGraphFrame"));
    auto *layout = new QVBoxLayout(frame);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(graph);
    return frame;
}

} // namespace

SensorsPopup::SensorsPopup(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("monitorPopup"));
    popupscale::watch(this);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    popupscale::setSpacing(root, 4);

    m_emptyLabel = new QLabel(tr("No sensors to show"), this);
    m_emptyLabel->setObjectName(QStringLiteral("monitorEmptyLabel"));
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    root->addWidget(m_emptyLabel);

    m_scroll = new PopupScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("sensorsScroll"));
    m_scroll->hide();

    m_container = new QWidget(m_scroll);
    m_container->setObjectName(QStringLiteral("monitorList"));
    m_listLayout = new QVBoxLayout(m_container);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    popupscale::setSpacing(m_listLayout, 4);
    m_scroll->setWidget(m_container);

    root->addWidget(m_scroll);
}

void SensorsPopup::setSensors(const QList<SensorDescriptor> &sensors)
{
    m_rows.clear();
    while (QLayoutItem *item = m_listLayout->takeAt(0)) {
        if (QWidget *w = item->widget()) {
            w->hide();
            w->deleteLater();
        }
        delete item;
    }

    if (sensors.isEmpty()) {
        m_scroll->hide();
        m_emptyLabel->show();
        adjustSize();
        return;
    }

    const auto stops = gradientStops();
    QString currentChip;

    for (const SensorDescriptor &desc : sensors) {
        if (desc.chip != currentChip) {
            const bool first = currentChip.isEmpty();
            currentChip = desc.chip;
            auto *header = new QLabel(currentChip, m_container);
            header->setObjectName(QStringLiteral("monitorSectionHeader"));
            header->setIndent(0); // avoid QLabel's extra auto-indent when QSS padding gives a frameWidth
            if (first)
                header->setProperty("first", true);
            m_listLayout->addWidget(header);
        }

        auto *card = new QFrame(m_container);
        card->setObjectName(QStringLiteral("monitorRow"));
        card->setProperty("compact", true);
        auto *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(0, 0, 0, 0);
        popupscale::setSpacing(cardLayout, 3);

        auto *topLine = new QHBoxLayout;
        topLine->setContentsMargins(0, 0, 0, 0);
        popupscale::setSpacing(topLine, 8);

        auto *nameLabel = new ElidedLabel(desc.label, Qt::ElideRight, card);
        nameLabel->setObjectName(QStringLiteral("monitorItemTitle"));
        topLine->addWidget(nameLabel, 1);

        auto *valLabel = new QLabel(QStringLiteral("--"), card);
        valLabel->setObjectName(QStringLiteral("monitorItemValue"));
        valLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        topLine->addWidget(valLabel, 0);
        cardLayout->addLayout(topLine);

        auto *g = new graphwidget(card);
        g->setSampleStep(m_sampleStep);
        g->setupgraphs({QColor(60, 185, 85)}, m_backColor);
        g->setVerticalGradient(stops);
        cardLayout->addWidget(makeGraphFrame(g, card));

        m_listLayout->addWidget(card);
        m_rows.insert(desc.id, {valLabel, g, {}, false, 0.0});
    }

    m_emptyLabel->hide();
    m_scroll->show();
    updateScrollHeight();
}

void SensorsPopup::configure(const QColor &backColor, int maxTemp, int warningTemp,
                             int criticalTemp, bool fahrenheit, int updateIntervalMs)
{
    const bool scaleChanged = (m_maxTemp != qMax(1, maxTemp));
    m_backColor = backColor;
    m_maxTemp = qMax(1, maxTemp);
    m_warningTemp = warningTemp;
    m_criticalTemp = criticalTemp;
    m_fahrenheit = fahrenheit;
    m_sampleStep = (updateIntervalMs <= 1000) ? 2.0 : 3.0;

    const auto stops = gradientStops();
    for (auto it = m_rows.begin(); it != m_rows.end(); ++it) {
        SensorRow &row = it.value();
        row.graph->setSampleStep(m_sampleStep);
        row.graph->setupgraphs({QColor(60, 185, 85)}, m_backColor);
        row.graph->setVerticalGradient(stops);
        if (scaleChanged && !row.historyCelsius.isEmpty()) {
            QList<qreal> scaled;
            scaled.reserve(row.historyCelsius.size());
            for (double c : std::as_const(row.historyCelsius))
                scaled.append(c / double(m_maxTemp));
            row.graph->setSeriesSamples(0, scaled);
        }
        if (row.hasReading)
            updateRowLabel(row);
    }
}

void SensorsPopup::addReading(const QString &id, double celsius)
{
    auto it = m_rows.find(id);
    if (it == m_rows.end())
        return;

    SensorRow &row = it.value();
    row.hasReading = true;
    row.lastCelsius = celsius;
    row.historyCelsius.append(celsius);
    if (row.historyCelsius.size() > kHistoryCapacity)
        row.historyCelsius.remove(0, row.historyCelsius.size() - kHistoryCapacity);

    row.graph->updategraph({celsius / double(m_maxTemp)});
    updateRowLabel(row);
}

void SensorsPopup::updateRowLabel(SensorRow &row)
{
    row.valueLabel->setText(formatTemp(row.lastCelsius));

    QString level = QStringLiteral("normal");
    if (row.lastCelsius >= m_criticalTemp)
        level = QStringLiteral("critical");
    else if (row.lastCelsius >= m_warningTemp)
        level = QStringLiteral("warning");

    if (row.valueLabel->property("level").toString() != level) {
        row.valueLabel->setProperty("level", level);
        row.valueLabel->style()->unpolish(row.valueLabel);
        row.valueLabel->style()->polish(row.valueLabel);
    }
}

void SensorsPopup::updateScrollHeight()
{
    m_listLayout->invalidate();
    m_listLayout->activate();
    m_scroll->updateGeometry();
    updateGeometry();
    adjustSize();
}

QList<QPair<qreal, QColor>> SensorsPopup::gradientStops() const
{
    const qreal warnStop = qBound(0.05, double(m_warningTemp) / double(m_maxTemp), 0.90);
    const qreal critStop = qBound(warnStop + 0.05, double(m_criticalTemp) / double(m_maxTemp), 0.98);
    return {
        {0.0, QColor(60, 185, 85)},
        {warnStop, QColor(225, 165, 35)},
        {critStop, QColor(215, 65, 65)},
        {1.0, QColor(215, 65, 65)},
    };
}

QString SensorsPopup::formatTemp(double celsius) const
{
    return m_fahrenheit ? QString::number(int(32 + 1.8 * celsius)) + QChar(0x00B0) + QLatin1Char('F')
                        : QString::number(int(celsius)) + QChar(0x00B0) + QLatin1Char('C');
}
