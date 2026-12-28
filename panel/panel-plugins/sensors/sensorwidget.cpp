// SPDX-License-Identifier: LGPL-3.0-or-later

#include "sensorwidget.h"
#include "colorconfig.h"
#include "panelconfig.h"
#include "sensorsconfig.h"

#include <QPainter>
#include <QSettings>

class SensorTempLabel : public QLabel
{
public:
    using QLabel::QLabel;

    void setFahrenheit(bool fahrenheit)
    {
        if (m_fahrenheit == fahrenheit)
            return;
        m_fahrenheit = fahrenheit;
        updateGeometry();
    }

    void setTempState(double temp, int warning, int critical)
    {
        m_temp = temp;
        m_warning = warning;
        m_critical = critical;
        update();
    }

    QSize sizeHint() const override
    {
        const QFontMetrics metrics = fontMetrics();
        QChar widestDigit = QLatin1Char('0');
        int digitW = -1;
        for (int d = 0; d <= 9; ++d) {
            const QChar c(QLatin1Char('0' + d));
            const int w = metrics.horizontalAdvance(c);
            if (w > digitW) {
                digitW = w;
                widestDigit = c;
            }
        }
        const QString suffix = QString(QChar(0x00B0)) + (m_fahrenheit ? QLatin1Char('F') : QLatin1Char('C'));
        const QString sample = QString(m_fahrenheit ? QLatin1Char('2') : QLatin1Char('1'))
                               + QString(2, widestDigit) + suffix;
        const int width = qMax(qMax(metrics.horizontalAdvance(sample),
                                    metrics.horizontalAdvance(QStringLiteral("N/A"))),
                               metrics.horizontalAdvance(text()));
        return {width, metrics.height()};
    }

    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        QPen pen(palette().color(QPalette::WindowText));
        if (m_temp >= m_critical)
            pen.setColor(Qt::red);
        else if (m_temp >= m_warning)
            pen.setColor(Qt::yellow);
        painter.setPen(pen);
        painter.drawText(0, 0, width(), height(), Qt::AlignCenter, text());
    }

private:
    bool m_fahrenheit = false;
    double m_temp = 0;
    int m_warning = 0;
    int m_critical = 0;
};

SensorWidget::SensorWidget(const PanelAppletContext &context, QWidget *parent)
    : panelbutton(Custom, parent), instanceId(context.instanceId), panelScale(context.panelScale)
{
    mSensors = new Sensors;
    mDetectedChips = mSensors->getDetectedChips();

    tempLabel = new SensorTempLabel(this);
    tempLabel->setText(QString());

    auto *hlayout = new QHBoxLayout(this);
    hlayout->setContentsMargins(QMargins(0, 0, 0, 0));
    hlayout->addWidget(tempLabel);

    bars = new QFrame(this);
    bars->setObjectName(QStringLiteral("sensorBars"));
    barlayout = new QBoxLayout(QBoxLayout::LeftToRight, bars);
    hlayout->addWidget(bars);
    applyBarOrientation(context.orientation);

    popupContent = new SensorsPopup;

    auto *vlayout = new QVBoxLayout;
    vlayout->setContentsMargins(0, 0, 0, 0);
    vlayout->addWidget(popupContent);
    popupbox = new popup(vlayout, this, CenteredOnWidget);
    connect(this, &panelbutton::leftclicked, this, &SensorWidget::togglePopup);

    timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &SensorWidget::updateSensor);

    loadSettings();
}

SensorWidget::~SensorWidget()
{
    if (timer)
        timer->stop();
    if (popupbox)
        popupbox->closepopup();
    delete popupbox;
    delete mSensors;
}

void SensorWidget::applyBarOrientation(Qt::Orientation panelOrientation)
{
    // Bars run across the panel: vertical on a horizontal panel.
    const bool vertical_panel = (panelOrientation == Qt::Vertical);
    barorientation = vertical_panel ? Qt::Horizontal : Qt::Vertical;
    barlayout->setDirection(vertical_panel ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    if (vertical_panel)
        bars->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    else
        bars->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
}

void SensorWidget::onPanelEdgeChanged(Qt::Edge, Qt::Orientation orientation)
{
    applyBarOrientation(orientation);
    loadSettings();
}

void SensorWidget::onPanelScaleChanged(qreal scale)
{
    if (qFuzzyCompare(panelScale, scale))
        return;
    panelScale = scale;
    applyBarGeometry();
    updateGeometry();
}

void SensorWidget::applyBarGeometry()
{
    const int scaledSpacing = panelconfig::scalePx(qMax(0, barspacing), panelScale);
    const int scaledMargin = panelconfig::scalePx(qMax(0, margin), panelScale);
    const int scaledWidth = panelconfig::scalePx(qMax(1, barwidth), panelScale);
    barlayout->setSpacing(scaledSpacing);
    if (barorientation == Qt::Vertical)
        barlayout->setContentsMargins(scaledMargin, 0, scaledMargin, 0);
    else
        barlayout->setContentsMargins(0, scaledMargin, 0, scaledMargin);
    for (SensorBar *bar : std::as_const(barlist)) {
        if (barorientation == Qt::Vertical)
            bar->setFixedWidth(scaledWidth);
        else
            bar->setFixedHeight(scaledWidth);
    }
}

void SensorWidget::loadSettings()
{
    namespace cfg = sensorsconfig;
    timer->stop();

    QSettings settings(QStringLiteral("Forest"), panelconfig::instanceSettings(instanceId));
    settings.sync();
    mTimeUpdat = qMax(1, settings.value(cfg::updateinterval, cfg::updateinterval_default).toInt()) * 1000;
    mFahrenheit = settings.value(cfg::fahrenheit, cfg::fahrenheit_default).toBool();
    shownsensor = settings.value(cfg::sensor).toString();
    displaytype = settings.value(cfg::display, cfg::display_text).toString();
    warningtemp = settings.value(cfg::warningtemp, cfg::warningtemp_default).toInt();
    criticaltemp = settings.value(cfg::criticaltemp, cfg::criticaltemp_default).toInt();
    hiddensensors = settings.value(cfg::hiddensensors).toStringList();

    barwidth = settings.value(cfg::barwidth, cfg::barwidth_default).toInt();
    barspacing = settings.value(cfg::barspacing, cfg::barspacing_default).toInt();
    margin = settings.value(cfg::margin, cfg::margin_default).toInt();
    maxtemp = qMax(1, settings.value(cfg::maxtemp, cfg::maxtemp_default).toInt());
    backcolor = colorconfig::read(settings, cfg::backcolor, cfg::backcolor_default);

    updatePopupSensors();
    if (popupContent)
        popupContent->configure(backcolor, maxtemp, warningtemp, criticaltemp, mFahrenheit, mTimeUpdat);

    const bool showbars = (displaytype == cfg::display_bars);
    tempLabel->setFahrenheit(mFahrenheit);
    tempLabel->setVisible(!showbars);
    bars->setVisible(showbars);
    bars->setStyleSheet(QStringLiteral("#sensorBars { background: %1; }").arg(backcolor.name(QColor::HexArgb)));
    qDeleteAll(barlist); // rebuilt by updateSensor() with the new width
    barlist.clear();
    applyBarGeometry();

    updateSensor();

    timer->start(mTimeUpdat);
}

void SensorWidget::updatePopupSensors()
{
    QList<SensorDescriptor> shown;
    for (const Chip &chip : mDetectedChips) {
        for (const Feature &feature : chip.getFeatures()) {
            const QString id = sensorsconfig::sensor_id(chip, feature);
            if (feature.getType() == SENSORS_FEATURE_TEMP && !hiddensensors.contains(id))
                shown.append({id, QString::fromStdString(chip.getName()), QString::fromStdString(feature.getLabel())});
        }
    }
    if (shown == popupsensors)
        return; // rebuilding drops the graphs' history
    popupsensors = shown;
    popupContent->setSensors(shown);
    if (popupbox->isVisible())
        popupbox->adjustSize();
}

QString SensorWidget::formatTemp(double celsius)
{
    return mFahrenheit ? QString::number(int(celsius2fahrenheit(celsius))) + QChar(0x00B0) + QStringLiteral("F")
                       : QString::number(int(celsius)) + QChar(0x00B0) + QStringLiteral("C");
}

void SensorWidget::togglePopup()
{
    if (!popupbox)
        return;
    if (popupbox->isVisible())
        popupbox->closepopup();
    else
        popupbox->showpopup();
}

void SensorWidget::updateSensor()
{
    temps.clear();

    int index = -1;
    bool shownfound = false;
    bool anysensor = false;

    for (unsigned int i = 0; i < mDetectedChips.size(); ++i) {
        const std::vector<Feature> &features = mDetectedChips[i].getFeatures();
        for (unsigned int j = 0; j < features.size(); ++j) {
            if (features[j].getType() != SENSORS_FEATURE_TEMP)
                continue;
            index++;
            anysensor = true;
            const QString id = sensorsconfig::sensor_id(mDetectedChips[i], features[j]);
            const bool showbars = displaytype == sensorsconfig::display_bars;
            const bool hidden = hiddensensors.contains(id);
            // First sensor until the chosen one turns up.
            const bool intext = !showbars && (index == 0 || (!shownfound && id == shownsensor));
            if (hidden && !intext)
                continue; // not worth reading
            const double curTemp = features[j].getValue(SENSORS_SUBFEATURE_TEMP_INPUT);

            if (popupContent && !hidden)
                popupContent->addReading(id, curTemp);

            if (showbars)
                temps.append(int(curTemp));

            if (intext) {
                shownfound = (id == shownsensor);
                iconTemp = curTemp;
            }
        }
    }

    if (displaytype == sensorsconfig::display_bars) {
        if (barlist.size() != temps.size()) {
            qDeleteAll(barlist);
            barlist.clear();
            const int scaledWidth = panelconfig::scalePx(qMax(1, barwidth), panelScale);
            for (int i = 0; i < temps.size(); ++i) {
                auto *bar = new SensorBar(barorientation);
                if (barorientation == Qt::Vertical)
                    bar->setFixedWidth(scaledWidth);
                else
                    bar->setFixedHeight(scaledWidth);
                barlayout->addWidget(bar);
                barlist.append(bar);
            }
        }
        for (int i = 0; i < temps.size(); ++i)
            barlist[i]->setValue(double(temps[i]) / maxtemp);
    } else {
        tempLabel->setText(anysensor ? formatTemp(iconTemp) : QStringLiteral("N/A"));
        tempLabel->setTempState(iconTemp, warningtemp, criticaltemp);
    }
}

double SensorWidget::celsius2fahrenheit(double celsius)
{
    return 32 + 1.8 * celsius;
}
