// SPDX-License-Identifier: LGPL-3.0-or-later

#include "clock.h"
#include "clockconfig.h"
#include "panelconfig.h"

#include <QLocale>
#include <QSettings>
#include <QVBoxLayout>

clockplug::clockplug(const PanelAppletContext &context, QWidget *parent)
    : panelbutton(Text, parent), instanceId(context.instanceId), orientation(context.orientation)
{
    setText(QStringLiteral("12:00"));

    uptimer = new QTimer(this);
    uptimer->setSingleShot(true);
    connect(uptimer, &QTimer::timeout, this, &clockplug::updatetime);

    cwidget = new QCalendarWidget;
    auto *popuplayout = new QVBoxLayout;
    popuplayout->addWidget(cwidget);
    popupbox = new popup(popuplayout, this, CenteredOnWidget);

    loadsettings();

    connect(this, &panelbutton::leftclicked, this, &clockplug::showpopup);
}

clockplug::~clockplug()
{
    delete popupbox;
}

void clockplug::loadsettings()
{
    QSettings settings(QStringLiteral("Forest"), panelconfig::instanceSettings(instanceId));
    settings.sync();
    twelvehour = settings.value(clockconfig::twelvehour, clockconfig::twelvehour_default).toBool();
    showseconds = settings.value(clockconfig::showseconds, clockconfig::showseconds_default).toBool();
    const bool vertical = orientation == Qt::Vertical; // one part per line
    time_format = QStringLiteral("h:mm");
    if (showseconds)
        time_format += vertical ? QStringLiteral("\nss") : QStringLiteral(":ss");
    if (twelvehour)
        time_format += vertical ? QStringLiteral("\nAP") : QStringLiteral(" AP");
    if (vertical)
        time_format += QStringLiteral("\ndd/MM");
    updatetime();
    updateGeometry();
}

QSize clockplug::textSizeHint() const
{
    const QFontMetrics metrics = fontMetrics();
    const auto widestOf = [&](const QStringList &candidates) {
        QString best;
        int maxW = -1;
        for (const QString &s : candidates) {
            const int w = metrics.horizontalAdvance(s);
            if (w > maxW) {
                maxW = w;
                best = s;
            }
        }
        return best;
    };
    const auto widestDigit = [&](int from, int to) {
        QChar best(QLatin1Char('0' + from));
        int maxW = -1;
        for (int d = from; d <= to; ++d) {
            const QChar c(QLatin1Char('0' + d));
            const int w = metrics.horizontalAdvance(c);
            if (w > maxW) {
                maxW = w;
                best = c;
            }
        }
        return best;
    };

    const QChar d09 = widestDigit(0, 9);
    const QString mm = QString(widestDigit(0, 5)) + d09;
    QStringList hours;
    for (int h = twelvehour ? 1 : 0; h <= (twelvehour ? 12 : 23); ++h)
        hours.append(QString::number(h));
    const QString hour = widestOf(hours);
    const QString ap = widestOf({QTime(0, 0).toString(QStringLiteral("AP")),
                                 QTime(12, 0).toString(QStringLiteral("AP"))});

    QString sample = hour + QLatin1Char(':') + mm;
    if (orientation == Qt::Vertical) {
        const QString dd = widestOf({QString(widestDigit(0, 2)) + d09, QStringLiteral("30"), QStringLiteral("31")});
        const QString MM = widestOf({QString(QLatin1Char('0')) + d09, QStringLiteral("10"), QStringLiteral("11"), QStringLiteral("12")});
        if (showseconds)
            sample += QLatin1Char('\n') + mm;
        if (twelvehour)
            sample += QLatin1Char('\n') + ap;
        sample += QLatin1Char('\n') + dd + QLatin1Char('/') + MM;
    } else {
        if (showseconds)
            sample += QLatin1Char(':') + mm;
        if (twelvehour)
            sample += QLatin1Char(' ') + ap;
    }
    return textSize(sample).expandedTo(textSize(text()));
}

void clockplug::onPanelEdgeChanged(Qt::Edge, Qt::Orientation newOrientation)
{
    orientation = newOrientation;
    loadsettings();
}

void clockplug::updatetime()
{
    QDateTime now = QDateTime::currentDateTime();
    setText(now.toString(time_format));

    // Fire on the next second/minute boundary instead of polling at 1 Hz.
    const QTime t = now.time();
    uptimer->start(showseconds ? 1000 - t.msec() : (60 - t.second()) * 1000 - t.msec());

    // Also update calendar widget when the day changes
    QDate date = now.date();
    if (date != currentDate) {
        currentDate = date;
        cwidget->setSelectedDate(date);
        setToolTip(QLocale().toString(date, QLocale::LongFormat));
    }
}
