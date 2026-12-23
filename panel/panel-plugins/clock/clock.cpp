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
